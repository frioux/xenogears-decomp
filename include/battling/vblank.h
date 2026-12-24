#ifndef _XENO_BATTLING_VBLANK_H
#define _XENO_BATTLING_VBLANK_H

#include "common.h"
#include "system/sound.h"
#include "system/controller.h"

// Vertical blanks played (saved games keep it and the menu shows it as the play time).
// This overlay's code was built with it volatile: its main loop (BattleRunMainLoop) keeps a load
// whose value is never used, which gcc deletes for an ordinary variable, and BattleSetMarkedTextColor
// loads it twice in a row. The main executable's and the pause menu's code do not match with
// volatile, so include/system/controller.h declares it so only for this overlay's units.
// Counted up by ControllerUpdate, the VSyncCallback handler.

extern s16 g_BattleDebugFlags;
extern s16 g_BattleFrameWaitCount;
extern AudioManager* g_BattlingAudioManager; // the battle's music

#endif
