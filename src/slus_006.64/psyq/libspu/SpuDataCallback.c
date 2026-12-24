#include "common.h"

#include "libspu_internal.h"

#include "psyq/interrupts.h"
extern VoidCallback_t DMACallback(int dma, VoidCallback_t fn);

void _SpuDataCallback(SpuTransferCallbackProc func) {
    DMACallback(4, func);
}