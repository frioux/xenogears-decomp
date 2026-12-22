#ifndef _XENO_BATTLING_VBLANK_H
#define _XENO_BATTLING_VBLANK_H

#include "common.h"

// Vertical blanks played (saved games keep it and the menu shows it as the play time), counted
// up by ControllerUpdate, the VSyncCallback handler. include/system/controller.h declares it
// without volatile: the main executable's and the pause menu's code do not match with it, so
// volatile is not the variable's original type and this declaration stays in reports/probes.tsv.

extern volatile int g_SpuChannelMask;

#endif
