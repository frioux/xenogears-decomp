#include "common.h"

#include "libspu_internal.h"

#include "psyq/interrupts.h"
extern void InterruptCallback(unsigned int irq, VoidCallback_t fn);

void _SpuCallback(SpuIRQCallbackProc func) {
    InterruptCallback(9, func);
}