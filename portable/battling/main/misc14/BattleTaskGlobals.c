// Portable BattleSaveTaskGlobals and BattleLoadTaskGlobals: the task switcher's two words
// to and from an 8-byte buffer. A port that replaces the switcher (see the inventory in the
// README) replaces what these two hold; no call to either is found in the game.
//
// Verified by portable/test/run.py against the retail routines: random words.
#include "portable/battling.h"

void BattleSaveTaskGlobals(u32* pOut) {
    pOut[0] = g_BattleMainStackPointer;
    pOut[1] = g_BattleCurrentTask;
}

void BattleLoadTaskGlobals(u32* pIn) {
    g_BattleMainStackPointer = pIn[0];
    g_BattleCurrentTask = pIn[1];
}
