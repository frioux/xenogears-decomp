#include "common.h"

#include "psyq/libapi.h"

extern void StartCARD2(void);
extern void StopCARD2(void);

ASM_SOURCE("src/slus_006.64/psyq/libcard", _card_info);

void InitCARD(long val) {
    ChangeClearPAD(0);
    EnterCriticalSection();
    InitCARD2(val);
    _patch_card();
    _patch_card2();
    ExitCriticalSection();
}

void StartCARD(void) {
    EnterCriticalSection();
    StartCARD2();
    ChangeClearPAD(0);
    ExitCriticalSection();
}

long StopCARD(void) {
    StopCARD2();
    _patch_card2();
    _ExitCard();
}

// BIOS call stubs, as is _card_info above.
ASM_SOURCE("src/slus_006.64/psyq/libcard", InitCARD2);

ASM_SOURCE("src/slus_006.64/psyq/libcard", StartCARD2);

ASM_SOURCE("src/slus_006.64/psyq/libcard", StopCARD2);
