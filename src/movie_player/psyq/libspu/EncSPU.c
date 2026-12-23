#include "common.h"
#include "psyq/libpress.h"

// 16-bit words of one SPU ADPCM block: the header, then 28 samples of 4 bits
#define ENCSPU_BLOCK_SAMPLES 28
#define ENCSPU_BLOCK_WORDS 8

// Block header: the shift in the low bits, the loop flags in the high byte
#define ENCSPU_FLAG_LOOP_END 0x100
#define ENCSPU_FLAG_LOOP_REPEAT 0x200
#define ENCSPU_FLAG_LOOP_START 0x400
// Header of the block that ends a sound without a loop
#define ENCSPU_FLAG_STOP 0x700

// Input samples are limited to this range before they are quantized
#define ENCSPU_SAMPLE_MAX 0x77FF
#define ENCSPU_SAMPLE_MIN (-0x7800)
#define ENCSPU_MAX_SHIFT 12

// The samples are scaled up by this many bits while they are quantized
#define ENCSPU_FRACTION_BITS 10
#define ENCSPU_SHIFT_DOWN(x) ((x) < 0 ? -(-(x) >> ENCSPU_FRACTION_BITS) : (x) >> ENCSPU_FRACTION_BITS)
#define ENCSPU_CLAMP_SHORT(x)  \
    if ((x) > 0x7FFF) {        \
        (x) = 0x7FFF;          \
    }                          \
    if ((x) < -0x8000) {       \
        (x) = -0x8000;         \
    }

extern short g_EncSPUContinueShift; // shift of the last block, -1 when no encode is under way

void EncSPUQuantizeBlock(u_short* src, short* dst, short* pShift, long byteSwap, long* work);
long EncSPUEncode(u_short* src, short* dst, long size, long loopStart, long loop, long byteSwap,
                  long proceed, short* work);

// Parked: 96.86%, 97 of 97 instructions. One difference: retail scales the clamped sample with
// `sll 16; sra 16; sll 10` where combine folds the last two into `sra 6`; the scaled value and its
// magnitude then swap $v0 and $v1. (The magnitude is cc1's abs pattern, the shift search a `for`.)
// Lead: combine keeps the pair only if the sign-extended sample has another use before or after the
// shift; no source for one that leaves no instruction behind was found. Ruled out: long, short and
// u_short samples, `*`, `<<=`, chained shifts, a 64-bit or bitfield step, a shift count variable,
// inline clamp and scale helpers, all four compilers, the permuter.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/movie_player/nonmatchings/psyq/libspu/EncSPU", EncSPUQuantizeBlock);
#else
void EncSPUQuantizeBlock(u_short* src, short* dst, short* pShift, long byteSwap, long* work) {
    long i;
    long max;
    long amplitude;
    long value;
    long mask;

    max = 0;
    for (i = 0; i < ENCSPU_BLOCK_SAMPLES; i++) {
        u_short raw = src[i];
        short sample;
        short clamped;

        if (byteSwap) {
            raw = (raw >> 8) | ((raw & 0xFF) << 8);
        }
        sample = raw;
        clamped = raw;
        if (sample > ENCSPU_SAMPLE_MAX) {
            clamped = ENCSPU_SAMPLE_MAX;
        }
        if (sample < ENCSPU_SAMPLE_MIN) {
            clamped = ENCSPU_SAMPLE_MIN;
        }
        value = clamped << ENCSPU_FRACTION_BITS;
        work[i] = value;
        value = value < 0 ? -value : value;
        if (max < value) {
            max = value;
        }
    }

    amplitude = ENCSPU_SHIFT_DOWN(max);
    ENCSPU_CLAMP_SHORT(amplitude);

    mask = 0x4000;
    for (*pShift = 0; *pShift < ENCSPU_MAX_SHIFT; ++*pShift) {
        if ((amplitude + (mask >> 3)) & mask) {
            break;
        }
        mask >>= 1;
    }

    for (i = 0; i < ENCSPU_BLOCK_SAMPLES; i++) {
        long rounded;

        value = work[i] << *pShift;
        value = ENCSPU_SHIFT_DOWN(value) + 0x800;
        rounded = value & ~0xFFF;
        ENCSPU_CLAMP_SHORT(rounded);
        dst[i] = rounded;
    }
}
#endif

long EncSPUEncode(u_short* src, short* dst, long size, long loopStart, long loop, long byteSwap,
                  long proceed, short* work) {
    short sampleBuffer[ENCSPU_BLOCK_SAMPLES];
    long longBuffer[ENCSPU_BLOCK_SAMPLES];
    short shift;
    short* quantized;
    u_short* pSample;
    long* longWork;
    long position;
    long count;
    long i;
    short flags;
    long finished;

    count = 0;
    finished = 0;
    quantized = sampleBuffer;
    longWork = longBuffer;
    shift = 0;
    if (work != NULL) {
        quantized = work;
        longWork = (long*)(work + ENCSPU_BLOCK_SAMPLES);
    }

    switch (proceed) {
    case ENCSPU_ENCODE_WHOLE:
    case ENCSPU_ENCODE_START:
        for (position = 0; position < ENCSPU_BLOCK_WORDS; position++) {
            dst[count++] = 0;
        }
        position = 0;
        break;
    case ENCSPU_ENCODE_CONTINUE:
    case ENCSPU_ENCODE_END:
        if (g_EncSPUContinueShift < 0) {
            return ENCSPU_ENCODE_ERROR;
        }
        shift = g_EncSPUContinueShift;
        position = 0;
        break;
    default:
        return ENCSPU_ENCODE_ERROR;
    }

    pSample = src;
    do {
        EncSPUQuantizeBlock(pSample, quantized, &shift, byteSwap, longWork);

        flags = ENCSPU_FLAG_LOOP_REPEAT;
        if (loop && loopStart >= 0 && position >= loopStart &&
            position < loopStart + ENCSPU_BLOCK_SAMPLES) {
            flags = ENCSPU_FLAG_LOOP_REPEAT | ENCSPU_FLAG_LOOP_START;
        }
        if (proceed == ENCSPU_ENCODE_WHOLE || proceed == ENCSPU_ENCODE_END) {
            if (position >= size - ENCSPU_BLOCK_SAMPLES) {
                finished = 1;
                if (loop) {
                    flags |= ENCSPU_FLAG_LOOP_END;
                }
            }
        }

        dst[count++] = flags | shift;
        for (i = 0; i < ENCSPU_BLOCK_SAMPLES; i += 4) {
            dst[count++] = (quantized[i + 3] & ~0xFFF) | ((quantized[i + 2] >> 4) & 0xF00) |
                           ((quantized[i + 1] >> 8) & 0xF0) | ((quantized[i] >> 12) & 0xF);
        }

        position += ENCSPU_BLOCK_SAMPLES;
        pSample += ENCSPU_BLOCK_SAMPLES;
    } while (position < size && !finished);

    if (proceed & (ENCSPU_ENCODE_START | ENCSPU_ENCODE_CONTINUE)) {
        g_EncSPUContinueShift = shift;
    } else {
        if (!loop) {
            dst[count++] = ENCSPU_FLAG_STOP;
            for (position = 1; position < ENCSPU_BLOCK_WORDS; position++) {
                dst[count++] = 0;
            }
        }
        g_EncSPUContinueShift = -1;
    }
    return count * sizeof(short);
}

long EncSPU(ENCSPUENV* env) {
    return EncSPUEncode((u_short*)env->src, env->dest, env->size >> 1, env->loop_start >> 1, env->loop,
                        env->byte_swap, env->proceed, env->work);
}
