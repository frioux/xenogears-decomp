#include "common.h"
#include "system/controller.h"
#include "system/memory.h"
#include "psyq/libapi.h"
#include "psyq/libgpu.h"
#include "psyq/libsn.h"
#include "psyq/pc.h"
#include "system/kernel.h"
#include "psyq/stdio.h"
#include "system/memory_map.h"

// Frames a button is held before ControllerPoll starts repeating it
#define CONTROLLER_REPEAT_DELAY_FRAMES 32
// The buttons g_ControllerButtonMappings can exchange
#define CONTROLLER_REMAPPABLE_BUTTON_COUNT 8
// The play time clock stops here
#define CONTROLLER_PLAY_TIME_HOURS_MAX 100
// ControllerActuator.phase
#define CONTROLLER_ACTUATOR_IDLE 0
#define CONTROLLER_ACTUATOR_VIBRATING 1
#define CONTROLLER_ACTUATOR_STOPPING 2
// The TIM header GfxDumpVramToTim writes
#define GFX_TIM_MAGIC 0x10
#define GFX_TIM_16BIT 2

int ControllerGetButtonState(int controllerIndex) {
    ControllerBuffer* pController;

    pController = (ControllerBuffer*)&g_C1Buffer[controllerIndex * CONTROLLER_BUFFER_SIZE];
    g_ControllerType = 0;
    if (pController->status == CONTROLLER_STATUS_SUCCESS) {
        g_ControllerType = pController->id & 0xF0;
        if (g_ControllerType == CONTROLLER_INTERNAL_TYPE_DIGITAL_PAD || 
            g_ControllerType == CONTROLLER_INTERNAL_TYPE_ANALOG_PAD  || 
            g_ControllerType == CONTROLLER_INTERNAL_TYPE_ANALOG_STICK
        ) {
            return (
                ~pController->buttons2 & 0xFF) | 
                ((pController->buttons1 << 8) ^ 0xFF00);
        }
    }
    return 0;
}

int ControllerGetType(int controllerIndex) {
    int nController;
    int nType;

    nController = controllerIndex * CONTROLLER_BUFFER_SIZE;
    if (g_C1Buffer[nController] != CONTROLLER_STATUS_ERROR) {
        nType = g_C1Buffer[nController + CONTROLLER_TYPE] & 0xF0;
        switch (nType) {
            case CONTROLLER_INTERNAL_TYPE_DIGITAL_PAD:
                return CONTROLLER_TYPE_DIGITAL_PAD;
            case CONTROLLER_INTERNAL_TYPE_MOUSE:
                return CONTROLLER_TYPE_MOUSE;
            case CONTROLLER_INTERNAL_TYPE_ANALOG_PAD:
                return CONTROLLER_TYPE_ANALOG_PAD;
            case CONTROLLER_INTERNAL_TYPE_ANALOG_STICK:
                return CONTROLLER_TYPE_ANALOG_STICK;
            default:
                return CONTROLLER_TYPE_ERROR;
        }
    }
    
    return CONTROLLER_TYPE_NONE;
}

short ControllerRemapButtonState(short buttonState) {
    u_short nMaskedState;
    int i;

    nMaskedState = (u_short) buttonState & (
        CTRL_BTN_SELECT | CTRL_BTN_L3 | CTRL_BTN_R3 | CTRL_BTN_START |
        CTRL_BTN_UP | CTRL_BTN_RIGHT | CTRL_BTN_DOWN | CTRL_BTN_LEFT
    );
    
    for (i = 0; i < CONTROLLER_REMAPPABLE_BUTTON_COUNT; i++) {
        if (g_ControllerButtonMasks[i] & (u_short) buttonState) {
            nMaskedState |= g_ControllerButtonMasks[g_ControllerButtonMappings[i]];
        }
    };
    
    return nMaskedState;
}

// Analog Stick Controller (0x5A53) has some buttons rearranged.
// This function remaps these buttons so we have a uniform state
short ControllerRemapAnalogJoystickState(short buttonState) {
    short nMaskedState;

    // Mask out buttons which are rearranged on analog joystick controllers
    nMaskedState = buttonState & ~(
        CTRL_BTN_R2 | CTRL_BTN_L1 | CTRL_BTN_R1 | CTRL_BTN_TRIANGLE | CTRL_BTN_SQUARE
    );

    // Remap them
    if (buttonState & CTRL_ANALOG_STICK_BTN_TRIANGLE) {
        nMaskedState |= nMaskedState | CTRL_BTN_TRIANGLE;
    }
    if (buttonState & CTRL_ANALOG_STICK_BTN_L1) {
        nMaskedState |= CTRL_BTN_L1;
    }
    if (buttonState & CTRL_ANALOG_STICK_BTN_R1) {
        nMaskedState |= CTRL_BTN_R1;
    }
    if (buttonState & CTRL_ANALOG_STICK_BTN_R2) {
        nMaskedState |= CTRL_BTN_R2;
    }
    if (buttonState & CTRL_ANALOG_STICK_BTN_SQUARE) {
        nMaskedState |= CTRL_BTN_SQUARE;
    }
    return nMaskedState;
}

u_char ControllerStickToAnalogX(int buttonState) {
    return g_ControllerStickToAnalogX[((buttonState >> 0xC) & 0xF)];
}

u_char ControllerStickToAnalogY(int buttonState) {
    return g_ControllerStickToAnalogY[((buttonState >> 0xC) & 0xF)];
}

void ControllerPoll(void) {
    // Controller 1
    g_C1ButtonState =  ControllerGetButtonState(0);
    g_C1ButtonState = ControllerRemapButtonState(g_C1ButtonState); // Masking buttons

    if (g_ControllerType) {
        if (g_ControllerType == CONTROLLER_INTERNAL_TYPE_ANALOG_PAD) {
            g_C1ButtonState = ControllerRemapAnalogJoystickState(g_C1ButtonState);
            goto controller1_analog_stick;
        } else if (g_ControllerType == CONTROLLER_INTERNAL_TYPE_ANALOG_STICK) {
            controller1_analog_stick:
            g_C1RightStickXAxis = ((ControllerBuffer*)g_C1Buffer)[0].rightStickX;
            g_C1RightStickYAxis = ((ControllerBuffer*)g_C1Buffer)[0].rightStickY;
            g_C1LeftStickXAxis = ((ControllerBuffer*)g_C1Buffer)[0].leftStickX;
            g_C1LeftStickYAxis = ((ControllerBuffer*)g_C1Buffer)[0].leftStickY;
        } else {
            g_C1RightStickYAxis = 0;
            g_C1RightStickXAxis = 0;
            g_C1LeftStickXAxis = g_ControllerStickToAnalogX[(u16) g_C1ButtonState >> 0xC];
            g_C1LeftStickYAxis = g_ControllerStickToAnalogY[(u16) g_C1ButtonState >> 0xC];
        }
    } else {
        g_C1RightStickYAxis = 0;
        g_C1RightStickXAxis = 0;
        g_C1LeftStickYAxis = 0;
        g_C1LeftStickXAxis = 0;        
    }

    g_C1ButtonStateNewlyPressed = g_C1ButtonState ^ g_C1PrevButtonState;
    g_C1ButtonStateNewlyPressed &= g_C1ButtonState;
    g_C1PrevButtonState = g_C1ButtonState;

    // Was any button newly pressed?
    if (g_C1ButtonStateNewlyPressed)
        g_C1FramesSinceNewPress = 0;
    
    g_C1ButtonStatePressRepeat = g_C1ButtonState;
    if (g_C1FramesSinceNewPress < CONTROLLER_REPEAT_DELAY_FRAMES) {
        g_C1FramesSinceNewPress += 1;
        g_C1ButtonStatePressRepeat = g_C1ButtonStateNewlyPressed;
    } else if (g_PlayTimeVBlanks & 3) {
        g_C1ButtonStatePressRepeat = g_C1ButtonStateNewlyPressed;
    }

    // Controller 2
    g_C2ButtonState = ControllerGetButtonState(1);
    g_C2ButtonState = ControllerRemapButtonState(g_C2ButtonState);

    if (g_ControllerType) {
        if (g_ControllerType == CONTROLLER_INTERNAL_TYPE_ANALOG_PAD) {
            g_C2ButtonState = ControllerRemapAnalogJoystickState(g_C2ButtonState);
            goto controller2_analog_stick;
        } else if (g_ControllerType == CONTROLLER_INTERNAL_TYPE_ANALOG_STICK) {
            controller2_analog_stick:
            g_C2RightStickXAxis = ((ControllerBuffer*)g_C2Buffer)[0].rightStickX;
            g_C2RightStickYAxis = ((ControllerBuffer*)g_C2Buffer)[0].rightStickY;
            g_C2LeftStickXAxis = ((ControllerBuffer*)g_C2Buffer)[0].leftStickX;
            g_C2LeftStickYAxis = ((ControllerBuffer*)g_C2Buffer)[0].leftStickY;
        } else {
            g_C2RightStickYAxis = 0;
            g_C2RightStickXAxis = 0;
            g_C2LeftStickXAxis = g_ControllerStickToAnalogX[(u16) g_C2ButtonState >> 0xC];
            g_C2LeftStickYAxis = g_ControllerStickToAnalogY[(u16) g_C2ButtonState >> 0xC];
        }
    } else {
        g_C2RightStickYAxis = 0;
        g_C2RightStickXAxis = 0;
        g_C2LeftStickYAxis = 0;
        g_C2LeftStickXAxis = 0;   
    }
    
    g_C2ButtonStateNewlyPressed = g_C2ButtonState ^ g_C2PrevButtonState;
    g_C2ButtonStateNewlyPressed &= g_C2ButtonState;
    g_C2PrevButtonState = g_C2ButtonState;
    
    if (g_C2ButtonStateNewlyPressed)
        g_C2FramesSinceNewPress = 0;
    
    g_C2ButtonStatePressRepeat = g_C2ButtonState;
    if (g_C2FramesSinceNewPress < CONTROLLER_REPEAT_DELAY_FRAMES) {
        g_C2FramesSinceNewPress += 1;
        g_C2ButtonStatePressRepeat = g_C2ButtonStateNewlyPressed;
    } else if (g_PlayTimeVBlanks & 3) {
        g_C2ButtonStatePressRepeat = g_C2ButtonStateNewlyPressed;
    }
}

void ControllerPushState(void) {
    int i;

    if (g_ControllerNumStates < CONTROLLER_MAX_NUM_STATES) {
        g_ControllerNumStates += 1;
        i = g_ControllerCurStateWriteIndex & (CONTROLLER_MAX_NUM_STATES - 1);
        g_C1ButtonStatesPressed[i] = g_C1ButtonState;
        g_C2ButtonStatesPressed[i] = g_C2ButtonState;
        g_C1ButtonStatesNewlyPressed[i] = g_C1ButtonStateNewlyPressed;
        g_C2ButtonStatesNewlyPressed[i] = g_C2ButtonStateNewlyPressed;
        g_C1ButtonStatesPressRepeat[i] = g_C1ButtonStatePressRepeat;
        g_C2ButtonStatesPressRepeat[i] = g_C2ButtonStatePressRepeat;
        g_ControllerCurStateWriteIndex += 1;
    } else {
        g_ControllerIsStateStackFull = 1;
    }
}

int ControllerPopState(void) {
    int i;

    if (g_ControllerNumStates == 0) {
        return 0;
    }
    
    i = g_ControllerCurStateReadIndex & (CONTROLLER_MAX_NUM_STATES - 1);
    g_ControllerCurStateReadIndex++;
    g_C1ButtonState =  g_C1ButtonStatesPressed[i];
    g_C2ButtonState = g_C2ButtonStatesPressed[i];
    g_C1ButtonStateNewlyPressed = g_C1ButtonStatesNewlyPressed[i];
    g_C2ButtonStateNewlyPressed = g_C2ButtonStatesNewlyPressed[i];
    g_C1ButtonStatePressRepeat = g_C1ButtonStatesPressRepeat[i];
    g_C2ButtonStatePressRepeat = g_C2ButtonStatesPressRepeat[i];
    g_ControllerNumStates--;
    return g_ControllerNumStates + 1;
}

unsigned int ControllerGetNumStates() {
    return g_ControllerNumStates;
}

void ControllerResetState(void) {
    g_ControllerNumStates = 0;
    g_ControllerCurStateWriteIndex = 0;
    g_ControllerCurStateReadIndex = 0;
    g_ControllerIsStateStackFull = 0;
    D_80050200 = 1;
    D_800594EC = 0;
    D_800594E8 = 0;
    D_800594E0 = 0;
    D_800594DC = 0;
    D_800595CC = 0;
    D_800595C8 = 0;
    g_C2ButtonStatePressRepeat = 0;
    g_C1ButtonStatePressRepeat = 0;
    g_C2ButtonStateNewlyPressed = 0;
    g_C1ButtonStateNewlyPressed = 0;
    g_C2ButtonState = 0;
    g_C1ButtonState = 0;
}

extern u_char D_8005938C;
extern int g_ControllerDebugBreakEnabled;
extern int g_ControllerFrameCallback;
extern int D_80050204;

// Vibration state of one controller: the first four bytes are the buffer SendPAD
// transmits to it.
typedef struct {
    /* 0x0 */ u_char send0;
    /* 0x1 */ u_char send1;
    /* 0x2 */ u_char send2;
    /* 0x3 */ u_char send3;
    /* 0x4 */ short framesLeft;
    /* 0x6 */ u_char phase; // 1 while vibrating, 2 while the motor is being stopped, 0 when idle
    /* 0x7 */ u_char disabled;
} ControllerActuator; // Size: 0x8

extern ControllerActuator g_ControllerActuators[];

typedef struct {
    /* 0x0 */ u_long magic;
    /* 0x4 */ u_long flags;
    /* 0x8 */ u_long size;
    /* 0xC */ RECT rect;
} TimHeader; // Size: 0x14

extern void ControllerUpdateActuatorState(ControllerActuator* pState);
extern void SendPAD(void* pDest, int destSize, void* pSrc, int srcSize);

extern u_char g_PlayTimeStopped;
extern u_char g_PlayTimeFrameCounter;

void ControllerUpdatePlayTime(void) {
    int limit;

    limit = 60;
    if (g_PlayTimeStopped != 0)
        return;
    if (++g_PlayTimeFrameCounter == limit) {
        g_PlayTimeFrameCounter = 0;
        g_PlayTimeSeconds++;
    }
    if (g_PlayTimeSeconds == limit) {
        g_PlayTimeSeconds = 0;
        g_PlayTimeMinutes++;
    }
    if (g_PlayTimeMinutes == limit) {
        g_PlayTimeMinutes = 0;
        g_PlayTimeHours++;
    }
    if (g_PlayTimeHours == CONTROLLER_PLAY_TIME_HOURS_MAX)
        g_PlayTimeStopped = 1;
}

void GfxDumpVramToTim(RECT* pRect, char* pPath) {
    TimHeader header;
    int fd;

    StoreImage(pRect, (u_long*)VRAM_DUMP_OUTPUT_ADDR);
    header.magic = GFX_TIM_MAGIC;
    header.flags = GFX_TIM_16BIT;
    header.size = pRect->w * pRect->h * 2 + 0xC;
    header.rect.x = pRect->x;
    header.rect.y = pRect->y;
    header.rect.w = pRect->w;
    header.rect.h = pRect->h;
    fd = PCcreate(pPath, 0);
    PCwrite(fd, (char*)&header, 0x14);
    PCwrite(fd, (char*)VRAM_DUMP_OUTPUT_ADDR, pRect->w * pRect->h * 2);
    PCclose(fd);
}

typedef struct {
    /* 0x0 */ u_short red : 5;
    /* 0x0 */ u_short green : 5;
    /* 0x0 */ u_short blue : 5;
} Pixel16; // Size: 0x2

int GfxDumpVramToPpm(RECT* pRect, char* pPath) {
    char buffer[0x100];
    Pixel16* pSrc;
    u_char* pDst;
    int count;
    s32 i; // s32 and not int: the typedef is what makes cc1 keep retail's loop copy
    int fd;

    // The raw VRAM scratch buffers, spelled as literals
    // in the original (a bare lui), which is why they are not symbol references.
    StoreImage(pRect, (u_long*)VRAM_DUMP_BUFFER_ADDR);
    DrawSync(0);
    sprintf(buffer, "P6\r%d %d\r255\r", pRect->w, pRect->h);

    count = pRect->w * pRect->h;
    pSrc = (Pixel16*)VRAM_DUMP_BUFFER_ADDR;
    pDst = (u_char*)VRAM_DUMP_OUTPUT_ADDR;
    i = count;
    while (i-- != 0) {
        *pDst++ = pSrc->red << 3;
        *pDst++ = pSrc->green << 3;
        *pDst++ = pSrc->blue << 3;
        pSrc++;
    }

    fd = PCcreate(pPath, 0);
    if (fd == -1)
        return -1;
    PCwrite(fd, buffer, strlen(buffer));
    PCwrite(fd, (char*)VRAM_DUMP_OUTPUT_ADDR, count * 3);
    PCclose(fd);
    return 0;
}

void ControllerResetActuators(void) {
    g_ControllerActuators[0].send0 = 0;
    g_ControllerActuators[0].framesLeft = 0;
    g_ControllerActuators[0].phase = 0;
    g_ControllerActuators[0].disabled = 0;
    g_ControllerActuators[1] = g_ControllerActuators[0];
    SendPAD(&g_ControllerActuators[0], 4, &g_ControllerActuators[1], 4);
}

void ControllerUpdateActuatorState(ControllerActuator* pState) {
    if (pState->disabled) {
        return;
    }
    if (pState->framesLeft) {
        pState->send0 = 1;
        pState->send1 = 0x40;
        pState->send2 = 1;
        pState->send3 = 0;
        pState->phase = CONTROLLER_ACTUATOR_VIBRATING;
        pState->framesLeft -= 1;
    } else if (pState->phase == CONTROLLER_ACTUATOR_VIBRATING) {
        pState->send0 = 1;
        pState->send1 = 0x40;
        pState->send2 = 0;
        pState->send3 = 0;
        pState->phase = CONTROLLER_ACTUATOR_STOPPING;
    } else if (pState->phase == CONTROLLER_ACTUATOR_STOPPING) {
        pState->send0 = 0;
        pState->phase = CONTROLLER_ACTUATOR_IDLE;
    }
}

void ControllerUpdateActuators(void) {
    ControllerActuator* pState = g_ControllerActuators;

    ControllerUpdateActuatorState(&pState[0]);
    ControllerUpdateActuatorState(&pState[1]);
}

void ControllerSetActuatorDuration(int index, u_short frames) {
    g_ControllerActuators[index].framesLeft = frames;
}

void ControllerSetActuatorDisabled(int index, u_char disabled) {
    g_ControllerActuators[index].disabled = disabled;
}

void ControllerInit(void) {
    u_char* pMapping;
    int i;

    InitPAD(g_C1Buffer, CONTROLLER_BUFFER_SIZE, g_C1Buffer + CONTROLLER_BUFFER_SIZE, CONTROLLER_BUFFER_SIZE);
    StartPAD();
    ChangeClearPAD(0);
    ControllerResetState();
    ControllerResetActuators();

    D_80050204 = 0;
    D_8005938C = 1;
    g_ControllerDebugBreakEnabled = 0;
    i = CONTROLLER_REMAPPABLE_BUTTON_COUNT - 1;
    pMapping = &g_ControllerButtonMappings[CONTROLLER_REMAPPABLE_BUTTON_COUNT - 1];
    for (; i >= 0; i--) {
        *pMapping-- = i;
    }
    g_ControllerButtonMappings[0] = 1;
    g_ControllerButtonMappings[1] = 0;
    g_ControllerButtonMappings[2] = 3;
    g_ControllerButtonMappings[3] = 2;
}

void ControllerSetControllerFlag(u_char value) {
    D_8005938C = value;
}

void ControllerUpdate(void) {
    s32 pad[10]; // unused: reproduces the original's 0x40-byte frame
    g_PlayTimeVBlanks++;
    ControllerPoll();
    ControllerPushState();
    ControllerUpdatePlayTime();
    ControllerUpdateActuators();
    if (g_ControllerFrameCallback != 0)
        ((void (*)(void))g_ControllerFrameCallback)();
    if (g_DebugTable != -1 && g_ControllerDebugBreakEnabled != 0)
        pollhost();
}

void ControllerSetDebugBreak(int enabled) {
    g_ControllerDebugBreakEnabled = enabled;
}

void ControllerSetFrameCallback(int callback) {
    g_ControllerFrameCallback = callback;
}

void ControllerSetFlag80050200(int value) {
    D_80050200 = value;
}

int ControllerIsStateStackFull(void) {
    return g_ControllerIsStateStackFull;
}

void ControllerMergeStates(void) {
    u_short nC2PressRepeat;
    u_short nC1PressRepeat;
    u_short nC2NewlyPressed;
    u_short nC1NewlyPressed;
    u_short nC2ButtonState;
    u_short nC1ButtonState;

    nC2PressRepeat = 0;
    nC1PressRepeat = 0;
    nC2NewlyPressed = 0;
    nC1NewlyPressed = 0;
    nC2ButtonState = 0;
    nC1ButtonState = 0;

    if (ControllerIsStateStackFull()) {
        ControllerResetState();
    } else {
        while (ControllerPopState()) {
            nC1ButtonState |= g_C1ButtonState;
            nC2ButtonState |= g_C2ButtonState;
            nC1NewlyPressed |= g_C1ButtonStateNewlyPressed;
            nC2NewlyPressed |= g_C2ButtonStateNewlyPressed;
            nC1PressRepeat |= g_C1ButtonStatePressRepeat;
            nC2PressRepeat |= g_C2ButtonStatePressRepeat;
        }
    }

    g_C1ButtonState = nC1ButtonState;
    g_C2ButtonState = nC2ButtonState;
    g_C1ButtonStateNewlyPressed = nC1NewlyPressed;
    g_C2ButtonStateNewlyPressed = nC2NewlyPressed;
    g_C1ButtonStatePressRepeat = nC1PressRepeat;
    g_C2ButtonStatePressRepeat = nC2PressRepeat;
}

void ControllerDebugPrintBuffer(u_char* pBuffer) {
    int nCurAddr;
    int nEndAddr;
    int nSize;

    nSize = (pBuffer[CONTROLLER_TYPE] & 0xF) * 2 + 2;
    if (nSize != 0) {
        nCurAddr = (int)pBuffer;
        nEndAddr = nSize + nCurAddr;
        do {
            FontPrintf("%02x ", *(u_char*)nCurAddr);
            nCurAddr++;
        } while (nCurAddr < nEndAddr);
    }
    FontPrintf("\n");
    if (pBuffer[CONTROLLER_STATUS] == CONTROLLER_STATUS_SUCCESS) {
        if ((pBuffer[CONTROLLER_TYPE] & 0xF0) == CONTROLLER_INTERNAL_TYPE_DIGITAL_PAD) {
            FontPrintf("%04x\n", (~pBuffer[CONTROLLER_BUTTONS_2] & 0xFF) |
                ((pBuffer[CONTROLLER_BUTTONS_1] << 8) ^ 0xFF00));
        }
    }
}

void ControllerDebugPrint(void) {
    u_char* pBuffer;

    pBuffer = g_C1Buffer;
    ControllerDebugPrintBuffer(pBuffer);
    ControllerDebugPrintBuffer(pBuffer + CONTROLLER_BUFFER_SIZE);
    FontPrintf("vect0 %02x %02x\n", g_C1LeftStickXAxis, g_C1LeftStickYAxis);
    FontPrintf("vect1 %02x %02x\n", g_C2LeftStickXAxis, g_C2LeftStickYAxis);
    FontPrintf("PADD %04x %04x\n", g_C1ButtonState, g_C2ButtonState);
    while (ControllerPopState()) {
        FontPrintf("%04x %04x %04x %04x\n", ControllerGetButtonState(0), g_C1ButtonState,
            g_C1ButtonStateNewlyPressed, g_C1ButtonStatePressRepeat);
    }
}
