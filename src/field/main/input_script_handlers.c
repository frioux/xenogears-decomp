#include "common.h"
#include "field/actor.h"
#include "field/script_vm.h"

extern u16 g_FieldScriptButtonsLatched; // Held buttons state?
extern u16 g_FieldP1ButtonsPressed; // Buttons pressed this frame

void FieldScriptVMCheckControllerInput(u_short buttonState) {
    u_short nButtonMask;
    
    nButtonMask = FieldScriptVMGetInstructionArgument(1);
    if (nButtonMask & buttonState) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(3);
    }
}

void FieldScriptCheckControllerInputExact(u_short buttonState) {
    u_short buttonMask;

    buttonMask = FieldScriptVMGetInstructionArgument(1);
    if (buttonMask == buttonState) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(3);
    }
}

void FieldScriptCheckControllerInputExactPressed(void) {
    FieldScriptCheckControllerInputExact(g_FieldP1ButtonsPressed);
}

void FieldScriptCheckControllerInputExactLatched(void) {
    FieldScriptCheckControllerInputExact(g_FieldScriptButtonsLatched);
}

// Is button pressed handler
void FieldScriptCheckControllerInputMaskPressed(void) {
    FieldScriptVMCheckControllerInput(g_FieldP1ButtonsPressed);
}

void FieldScriptCheckControllerInputMaskLatched(void) {
    FieldScriptVMCheckControllerInput(g_FieldScriptButtonsLatched);
}

void FieldScriptClearLatchedButtons(void) {
    u_short scriptInstructionPointer = g_FieldScriptVMCurActor->scriptInstructionPointer;

    g_FieldScriptButtonsLatched = 0;
    g_FieldScriptVMCurActor->scriptInstructionPointer = scriptInstructionPointer + 1;
}
