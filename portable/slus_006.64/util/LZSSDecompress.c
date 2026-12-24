// Portable LZSSDecompress and LZSSHeapDecompress (src/slus_006.64/util/*.s).
//
// The data: a little-endian word with the expanded size, then groups of one flag byte and
// eight items, bit 0 of the flags describing the first. A clear bit is a literal byte. A
// set bit is two bytes b0 b1: copy (b1 >> 4) + 3 bytes from b0 | (b1 & 0xF) << 8 bytes
// back, one at a time, so a length above the offset repeats. The size is only tested
// before a flag byte, so the groups must end exactly on it. pCompressed must be word
// aligned; this version reads the size word as the host's, so it needs a little-endian
// host like the rest of portable/.
//
// Verified by portable/test/run.py against the retail routines: random well-formed
// streams of up to 40 groups, with offsets back to the start of the output (including 0,
// which copies a byte onto itself) and lengths that overlap; LZSSHeapDecompress also with
// the allocation failing.
#include "common.h"
#include "system/archive.h"
#include "system/memory.h"

#define LZSS_GROUP_ITEMS 8
#define LZSS_MIN_MATCH 3

void LZSSDecompress(void* pCompressed, void* pDecompressed) {
    const u8* pIn = (const u8*)pCompressed + sizeof(u32);
    u8* pOut = (u8*)pDecompressed;
    u8* pEnd = pOut + *(const u32*)pCompressed;
    int flags;
    int item;

    while (pOut != pEnd) {
        flags = *pIn++;
        for (item = 0; item < LZSS_GROUP_ITEMS; item++, flags >>= 1) {
            if (flags & 1) {
                int offset = pIn[0] | (pIn[1] & 0xF) << 8;
                int length = (pIn[1] >> 4) + LZSS_MIN_MATCH;
                const u8* pMatch = pOut - offset;

                pIn += 2;
                while (length-- != 0) {
                    *pOut++ = *pMatch++;
                }
            } else {
                *pOut++ = *pIn++;
            }
        }
    }
}

// Expands into a new heap block, or returns NULL if there is no room.
void* LZSSHeapDecompress(void* pCompressedData, int flags) {
    void* pDecompressed = HeapAlloc(*(const u32*)pCompressedData, flags);

    if (pDecompressed != NULL) {
        LZSSDecompress(pCompressedData, pDecompressed);
    }
    return pDecompressed;
}
