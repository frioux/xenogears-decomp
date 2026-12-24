// Portable BattlingSetMainTaskIndex.
//
// Verified by portable/test/run.py against the retail routine: random values.
#include "common.h"

extern s32 g_BattlingMainTaskIndex;

void BattlingSetMainTaskIndex(int index) {
    g_BattlingMainTaskIndex = index;
}
