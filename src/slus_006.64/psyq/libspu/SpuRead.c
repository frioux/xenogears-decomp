#include "common.h"

#include "libspu_internal.h"

extern s32 _spu_Fr(s32 addr, s32 size);

u_long SpuRead(u_char* addr, u_long size) {

    if (size > SPU_MAX_TRANSFER_SIZE) {
        size = SPU_MAX_TRANSFER_SIZE;
    }
    _spu_Fr((s32)addr, size);
    if (_spu_transferCallback == 0) {
        _spu_inTransfer = 0;
    }
    return size;
}