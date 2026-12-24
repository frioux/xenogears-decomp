// The software GTE declared in portable/include/portable/gte.h.
#include "portable/gte.h"

#define SF(command) (((command) >> 19) & 1)
#define LM(command) (((command) >> 10) & 1)

#define FLAG_MAC_POSITIVE(i) (1u << (31 - (i)))  // MAC1-3: bits 30-28
#define FLAG_MAC_NEGATIVE(i) (1u << (28 - (i)))  // MAC1-3: bits 27-25
#define FLAG_IR(i) (1u << (25 - (i)))            // IR1-3: bits 24-22
#define FLAG_COLOR(i) (1u << (22 - (i)))         // MAC1-3 to R, G, B: bits 21-19
#define FLAG_SZ (1u << 18)
#define FLAG_DIVIDE (1u << 17)
#define FLAG_MAC0_POSITIVE (1u << 16)
#define FLAG_MAC0_NEGATIVE (1u << 15)
#define FLAG_SX (1u << 14)
#define FLAG_SY (1u << 13)
#define FLAG_IR0 (1u << 12)
#define FLAG_SUMMARY_BITS 0x7F87E000u
#define FLAG_WRITABLE 0x7FFFF000u

static struct {
    u32 data[32];
    u32 control[32];
    u32 flag;
} s_Gte;

// Register access

static s16 Low16(u32 value) {
    return (s16)value;
}

static s16 High16(u32 value) {
    return (s16)(value >> 16);
}

static u32 PackColorChannel(s32 ir) {
    s32 c = ir >> 7;
    return c < 0 ? 0 : c > 0x1F ? 0x1F : c;
}

u32 GteReadData(int reg) {
    switch (reg) {
    case GTE_SXYP:
        return s_Gte.data[GTE_SXY2];
    case GTE_IRGB:
    case GTE_ORGB:
        return PackColorChannel((s32)s_Gte.data[GTE_IR1]) | PackColorChannel((s32)s_Gte.data[GTE_IR2]) << 5 |
               PackColorChannel((s32)s_Gte.data[GTE_IR3]) << 10;
    default:
        return s_Gte.data[reg];
    }
}

void GteWriteData(int reg, u32 value) {
    u32 bits;

    switch (reg) {
    case GTE_VZ0:
    case GTE_VZ1:
    case GTE_VZ2:
    case GTE_IR0:
    case GTE_IR1:
    case GTE_IR2:
    case GTE_IR3:
        s_Gte.data[reg] = (u32)(s32)(s16)value;
        break;
    case GTE_OTZ:
    case GTE_SZ0:
    case GTE_SZ1:
    case GTE_SZ2:
    case GTE_SZ3:
        s_Gte.data[reg] = value & 0xFFFF;
        break;
    case GTE_SXYP:
        s_Gte.data[GTE_SXY0] = s_Gte.data[GTE_SXY1];
        s_Gte.data[GTE_SXY1] = s_Gte.data[GTE_SXY2];
        s_Gte.data[GTE_SXY2] = value;
        break;
    case GTE_IRGB:
        s_Gte.data[GTE_IR1] = (value & 0x1F) << 7;
        s_Gte.data[GTE_IR2] = ((value >> 5) & 0x1F) << 7;
        s_Gte.data[GTE_IR3] = ((value >> 10) & 0x1F) << 7;
        break;
    case GTE_ORGB:
    case GTE_LZCR:
        break;
    case GTE_LZCS:
        s_Gte.data[GTE_LZCS] = value;
        bits = (s32)value < 0 ? ~value : value;
        s_Gte.data[GTE_LZCR] = bits == 0 ? 32 : (u32)__builtin_clz(bits);
        break;
    default:
        s_Gte.data[reg] = value;
        break;
    }
}

u32 GteReadControl(int reg) {
    return reg == GTE_FLAG ? s_Gte.flag : s_Gte.control[reg];
}

void GteWriteControl(int reg, u32 value) {
    switch (reg) {
    case 4:   // RT33
    case 12:  // LLM33
    case 20:  // LCM33
    case GTE_H:  // unsigned in use, sign-extended when read back
    case GTE_DQA:
    case GTE_ZSF3:
    case GTE_ZSF4:
        s_Gte.control[reg] = (u32)(s32)(s16)value;
        break;
    case GTE_FLAG:
        s_Gte.flag = value & FLAG_WRITABLE;
        if (s_Gte.flag & FLAG_SUMMARY_BITS) {
            s_Gte.flag |= 1u << 31;
        }
        break;
    default:
        s_Gte.control[reg] = value;
        break;
    }
}

// Arithmetic

// One addition into MAC1, MAC2 or MAC3, which accumulate in 44 bits.
static s64 MacAdd(int i, s64 value) {
    if (value > 0x7FFFFFFFFFFLL) {
        s_Gte.flag |= FLAG_MAC_POSITIVE(i);
    } else if (value < -0x80000000000LL) {
        s_Gte.flag |= FLAG_MAC_NEGATIVE(i);
    }
    return (s64)((u64)value << 20) >> 20;
}

static s32 Limit(s64 value, s32 min, s32 max, u32 flag) {
    if (value < min) {
        s_Gte.flag |= flag;
        return min;
    }
    if (value > max) {
        s_Gte.flag |= flag;
        return max;
    }
    return (s32)value;
}

static void SetIr(int i, s32 value, int lm) {
    s_Gte.data[GTE_IR0 + i] = (u32)Limit(value, lm ? 0 : -0x8000, 0x7FFF, FLAG_IR(i));
}

// Stores a full-width result in MACi and its saturation in IRi.
static void SetMacIr(int i, s64 value, int shift, int lm) {
    s32 mac = (s32)(value >> shift);

    s_Gte.data[GTE_MAC0 + i] = (u32)mac;
    SetIr(i, mac, lm);
}

static s32 Mac(int i) {
    return (s32)s_Gte.data[GTE_MAC0 + i];
}

static s32 Ir(int i) {
    return (s32)s_Gte.data[GTE_IR0 + i];
}

static void SetMac0(s64 value) {
    if (value > 0x7FFFFFFFLL) {
        s_Gte.flag |= FLAG_MAC0_POSITIVE;
    } else if (value < -0x80000000LL) {
        s_Gte.flag |= FLAG_MAC0_NEGATIVE;
    }
    s_Gte.data[GTE_MAC0] = (u32)value;
}

// Pushes MAC1-3 / 16 and the code byte of RGBC on the colour FIFO.
static void PushColor(void) {
    u32 color = s_Gte.data[GTE_RGBC] & 0xFF000000;
    int i;

    for (i = 1; i <= 3; i++) {
        color |= (u32)Limit(Mac(i) >> 4, 0, 0xFF, FLAG_COLOR(i)) << ((i - 1) * 8);
    }
    s_Gte.data[GTE_RGB0] = s_Gte.data[GTE_RGB1];
    s_Gte.data[GTE_RGB1] = s_Gte.data[GTE_RGB2];
    s_Gte.data[GTE_RGB2] = color;
}

// Element (row, column) of a 3x3 matrix packed into five control registers.
static s32 Element(int base, int row, int column) {
    int n = row * 3 + column;
    u32 word = s_Gte.control[base + n / 2];

    return n & 1 ? High16(word) : Low16(word);
}

static void Vertex(int n, s32 v[3]) {
    if (n == 3) {
        v[0] = Ir(1);
        v[1] = Ir(2);
        v[2] = Ir(3);
    } else {
        v[0] = Low16(s_Gte.data[GTE_VXY0 + n * 2]);
        v[1] = High16(s_Gte.data[GTE_VXY0 + n * 2]);
        v[2] = (s32)s_Gte.data[GTE_VZ0 + n * 2];
    }
}

// MAC = (translation * 0x1000 + matrix * v) >> shift, IR = saturated MAC.
// translation is a control register base, or -1 for none.
static void Transform(s32 matrix[3][3], int translation, const s32 v[3], int shift, int lm) {
    s64 mac;
    int i, j;

    for (i = 0; i < 3; i++) {
        mac = translation < 0 ? 0 : (s64)(s32)s_Gte.control[translation + i] * 0x1000;
        for (j = 0; j < 3; j++) {
            mac = MacAdd(i + 1, mac + (s64)matrix[i][j] * v[j]);
        }
        SetMacIr(i + 1, mac, shift, lm);
    }
}

static void LoadMatrix(int base, s32 matrix[3][3]) {
    int i, j;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            matrix[i][j] = Element(base, i, j);
        }
    }
}

static void Mvmva(u32 command) {
    int shift = SF(command) * 12;
    int lm = LM(command);
    int which = (command >> 17) & 3;
    int translation = (command >> 13) & 3;
    s32 matrix[3][3];
    s32 v[3];
    int i;

    Vertex((command >> 15) & 3, v);
    if (which == 3) {
        // no fourth matrix: the hardware reads these stale values
        s32 red = (s_Gte.data[GTE_RGBC] & 0xFF) << 4;

        matrix[0][0] = -red;
        matrix[0][1] = red;
        matrix[0][2] = Ir(0);
        for (i = 0; i < 3; i++) {
            matrix[1][i] = Element(GTE_RT, 0, 2);
            matrix[2][i] = Element(GTE_RT, 1, 1);
        }
    } else {
        LoadMatrix(which == 0 ? GTE_RT : which == 1 ? GTE_LLM : GTE_LCM, matrix);
    }

    if (translation == 2) {
        // far colour translation is broken: the first product only sets flags
        for (i = 0; i < 3; i++) {
            s64 mac = (s64)(s32)s_Gte.control[GTE_FC + i] * 0x1000;

            mac = MacAdd(i + 1, mac + (s64)matrix[i][0] * v[0]);
            Limit((s32)(mac >> shift), -0x8000, 0x7FFF, FLAG_IR(i + 1));
            mac = MacAdd(i + 1, (s64)matrix[i][1] * v[1]);
            mac = MacAdd(i + 1, mac + (s64)matrix[i][2] * v[2]);
            SetMacIr(i + 1, mac, shift, lm);
        }
        return;
    }
    Transform(matrix, translation == 0 ? GTE_TR : translation == 1 ? GTE_BK : -1, v, shift, lm);
}

// H / SZ3 as the hardware computes it: a table lookup refined by one Newton step.
static u32 Divide(u32 h, u32 sz3) {
    u32 quotient;
    u32 n, d, u, index;
    int shift;

    if (h >= sz3 * 2) {
        s_Gte.flag |= FLAG_DIVIDE;
        return 0x1FFFF;
    }
    shift = __builtin_clz(sz3) - 16;
    n = h << shift;
    d = sz3 << shift;
    index = (d - 0x7FC0) >> 7;
    // the hardware table, generated by its formula
    u = (u32)((0x40000 / (index + 0x100) + 1) / 2 - 0x101);
    if ((s32)u < 0) {
        u = 0;
    }
    u += 0x101;
    d = (0x2000080 - d * u) >> 8;
    d = (0x0000080 + d * u) >> 8;
    quotient = (u32)(((u64)n * d + 0x8000) >> 16);
    return quotient > 0x1FFFF ? 0x1FFFF : quotient;
}

// Perspective transform of V0, V1 or V2. The depth cue (IR0) is computed for the last
// vertex of a command only.
static void Project(int n, int shift, int lm, int depthCue) {
    s32 v[3];
    s64 mac[3];
    s32 z;
    s64 screen;
    u32 quotient;
    s32 sx, sy;
    int i, j;

    Vertex(n, v);
    for (i = 0; i < 3; i++) {
        mac[i] = (s64)(s32)s_Gte.control[GTE_TR + i] * 0x1000;
        for (j = 0; j < 3; j++) {
            mac[i] = MacAdd(i + 1, mac[i] + (s64)Element(GTE_RT, i, j) * v[j]);
        }
    }
    SetMacIr(1, mac[0], shift, lm);
    SetMacIr(2, mac[1], shift, lm);
    // IR3's flag looks at the 12-bit-shifted value whatever sf says
    s_Gte.data[GTE_MAC3] = (u32)(s32)(mac[2] >> shift);
    z = (s32)(mac[2] >> 12);
    if (z < -0x8000 || z > 0x7FFF) {
        s_Gte.flag |= FLAG_IR(3);
    }
    sx = Mac(3);
    if (sx < (lm ? 0 : -0x8000)) {
        sx = lm ? 0 : -0x8000;
    } else if (sx > 0x7FFF) {
        sx = 0x7FFF;
    }
    s_Gte.data[GTE_IR3] = (u32)sx;

    s_Gte.data[GTE_SZ0] = s_Gte.data[GTE_SZ1];
    s_Gte.data[GTE_SZ1] = s_Gte.data[GTE_SZ2];
    s_Gte.data[GTE_SZ2] = s_Gte.data[GTE_SZ3];
    s_Gte.data[GTE_SZ3] = (u32)Limit(mac[2] >> 12, 0, 0xFFFF, FLAG_SZ);

    quotient = Divide(s_Gte.control[GTE_H] & 0xFFFF, s_Gte.data[GTE_SZ3]);
    screen = (s64)quotient * Ir(1) + (s32)s_Gte.control[GTE_OFX];
    SetMac0(screen);
    sx = Limit(screen >> 16, -0x400, 0x3FF, FLAG_SX);
    screen = (s64)quotient * Ir(2) + (s32)s_Gte.control[GTE_OFY];
    SetMac0(screen);
    sy = Limit(screen >> 16, -0x400, 0x3FF, FLAG_SY);
    GteWriteData(GTE_SXYP, (u32)(sx & 0xFFFF) | (u32)sy << 16);

    if (depthCue) {
        screen = (s64)quotient * (s16)s_Gte.control[GTE_DQA] + (s32)s_Gte.control[GTE_DQB];
        SetMac0(screen);
        s_Gte.data[GTE_IR0] = (u32)Limit(screen >> 12, 0, 0x1000, FLAG_IR0);
    }
}

// Interpolates from the colour held (unshifted) in in[] towards the far colour by IR0.
static void Interpolate(const s64 in[3], int shift, int lm) {
    int i;

    for (i = 0; i < 3; i++) {
        SetMacIr(i + 1, MacAdd(i + 1, (s64)(s32)s_Gte.control[GTE_FC + i] * 0x1000 - in[i]), shift, 0);
    }
    for (i = 0; i < 3; i++) {
        SetMacIr(i + 1, MacAdd(i + 1, (s64)Ir(i + 1) * Ir(0) + in[i]), shift, lm);
    }
}

static s64 ColorChannel(int reg, int i) {
    return (s_Gte.data[reg] >> (i * 8)) & 0xFF;
}

// Light colour from a normal: IR = LLM * V, then IR = BK + LCM * IR.
static void LightNormal(int n, int shift, int lm) {
    s32 matrix[3][3];
    s32 v[3];

    Vertex(n, v);
    LoadMatrix(GTE_LLM, matrix);
    Transform(matrix, -1, v, shift, lm);
    Vertex(3, v);
    LoadMatrix(GTE_LCM, matrix);
    Transform(matrix, GTE_BK, v, shift, lm);
}

// The primitive colour times IR, then optionally depth cued.
static void ApplyColor(int shift, int lm, int depthCue) {
    s64 in[3];
    int i;

    for (i = 0; i < 3; i++) {
        in[i] = (ColorChannel(GTE_RGBC, i) * Ir(i + 1)) << 4;
    }
    if (depthCue) {
        Interpolate(in, shift, lm);
    } else {
        for (i = 0; i < 3; i++) {
            SetMacIr(i + 1, MacAdd(i + 1, in[i]), shift, lm);
        }
    }
    PushColor();
}

static void DepthCueColor(int reg, int shift, int lm) {
    s64 in[3];
    int i;

    for (i = 0; i < 3; i++) {
        in[i] = ColorChannel(reg, i) << 16;
    }
    Interpolate(in, shift, lm);
    PushColor();
}

static void AverageZ(s32 sum, int scaleReg) {
    s64 mac = (s64)(s16)s_Gte.control[scaleReg] * sum;

    SetMac0(mac);
    s_Gte.data[GTE_OTZ] = (u32)Limit(mac >> 12, 0, 0xFFFF, FLAG_SZ);
}

void GteCommand(u32 command) {
    int shift = SF(command) * 12;
    int lm = LM(command);
    s32 v[3];
    s64 in[3];
    int i;

    s_Gte.flag = 0;
    switch (command & 0x3F) {
    case 0x01:  // RTPS
        Project(0, shift, lm, 1);
        break;
    case 0x30:  // RTPT
        Project(0, shift, lm, 0);
        Project(1, shift, lm, 0);
        Project(2, shift, lm, 1);
        break;
    case 0x06: {  // NCLIP
        s32 x[3], y[3];

        for (i = 0; i < 3; i++) {
            x[i] = Low16(s_Gte.data[GTE_SXY0 + i]);
            y[i] = High16(s_Gte.data[GTE_SXY0 + i]);
        }
        SetMac0((s64)x[0] * (y[1] - y[2]) + (s64)x[1] * (y[2] - y[0]) + (s64)x[2] * (y[0] - y[1]));
        break;
    }
    case 0x2D:  // AVSZ3
        AverageZ((s32)(s_Gte.data[GTE_SZ1] + s_Gte.data[GTE_SZ2] + s_Gte.data[GTE_SZ3]), GTE_ZSF3);
        break;
    case 0x2E:  // AVSZ4
        AverageZ((s32)(s_Gte.data[GTE_SZ0] + s_Gte.data[GTE_SZ1] + s_Gte.data[GTE_SZ2] + s_Gte.data[GTE_SZ3]),
                 GTE_ZSF4);
        break;
    case 0x0C: {  // OP
        s32 d1 = Element(GTE_RT, 0, 0), d2 = Element(GTE_RT, 1, 1), d3 = Element(GTE_RT, 2, 2);
        s64 mac1 = (s64)Ir(3) * d2 - (s64)Ir(2) * d3;
        s64 mac2 = (s64)Ir(1) * d3 - (s64)Ir(3) * d1;
        s64 mac3 = (s64)Ir(2) * d1 - (s64)Ir(1) * d2;

        SetMacIr(1, MacAdd(1, mac1), shift, lm);
        SetMacIr(2, MacAdd(2, mac2), shift, lm);
        SetMacIr(3, MacAdd(3, mac3), shift, lm);
        break;
    }
    case 0x12:  // MVMVA
        Mvmva(command);
        break;
    case 0x10:  // DPCS
        DepthCueColor(GTE_RGBC, shift, lm);
        break;
    case 0x2A:  // DPCT
        for (i = 0; i < 3; i++) {
            DepthCueColor(GTE_RGB0, shift, lm);
        }
        break;
    case 0x11:  // INTPL
        for (i = 0; i < 3; i++) {
            in[i] = (s64)Ir(i + 1) * 0x1000;
        }
        Interpolate(in, shift, lm);
        PushColor();
        break;
    case 0x29:  // DCPL
        ApplyColor(shift, lm, 1);
        break;
    case 0x1E:  // NCS
        LightNormal(0, shift, lm);
        PushColor();
        break;
    case 0x20:  // NCT
        for (i = 0; i < 3; i++) {
            LightNormal(i, shift, lm);
            PushColor();
        }
        break;
    case 0x1B:  // NCCS
        LightNormal(0, shift, lm);
        ApplyColor(shift, lm, 0);
        break;
    case 0x3F:  // NCCT
        for (i = 0; i < 3; i++) {
            LightNormal(i, shift, lm);
            ApplyColor(shift, lm, 0);
        }
        break;
    case 0x13:  // NCDS
        LightNormal(0, shift, lm);
        ApplyColor(shift, lm, 1);
        break;
    case 0x16:  // NCDT
        for (i = 0; i < 3; i++) {
            LightNormal(i, shift, lm);
            ApplyColor(shift, lm, 1);
        }
        break;
    case 0x1C:  // CC
    case 0x14: {  // CDP
        s32 matrix[3][3];

        Vertex(3, v);
        LoadMatrix(GTE_LCM, matrix);
        Transform(matrix, GTE_BK, v, shift, lm);
        ApplyColor(shift, lm, (command & 0x3F) == 0x14);
        break;
    }
    case 0x28:  // SQR
        for (i = 1; i <= 3; i++) {
            SetMacIr(i, (s64)Ir(i) * Ir(i), shift, lm);
        }
        break;
    case 0x3D:  // GPF
        for (i = 1; i <= 3; i++) {
            SetMacIr(i, MacAdd(i, (s64)Ir(i) * Ir(0)), shift, lm);
        }
        PushColor();
        break;
    case 0x3E:  // GPL
        for (i = 1; i <= 3; i++) {
            SetMacIr(i, MacAdd(i, (s64)((u64)(s64)Mac(i) << shift) + (s64)Ir(i) * Ir(0)), shift, lm);
        }
        PushColor();
        break;
    }
    if (s_Gte.flag & FLAG_SUMMARY_BITS) {
        s_Gte.flag |= 1u << 31;
    }
}
