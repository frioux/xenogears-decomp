#include "common.h"
#include "field/script_vm.h"
#include "field/actor.h"
#include "psyq/rand.h"

// The mask byte of an instruction: a set bit makes the argument an immediate
#define FIELD_SCRIPT_ARG1_IMMEDIATE 0x80
#define FIELD_SCRIPT_ARG2_IMMEDIATE 0x40
#define FIELD_SCRIPT_ARG3_IMMEDIATE 0x20
#define FIELD_SCRIPT_ARG4_IMMEDIATE 0x10
#define FIELD_SCRIPT_ARG5_IMMEDIATE 0x8
#define FIELD_SCRIPT_ARG6_IMMEDIATE 0x4
#define FIELD_SCRIPT_ARG7_IMMEDIATE 0x2
#define FIELD_SCRIPT_ARG8_IMMEDIATE 0x1

void FieldScriptVMHandlerNoOp(void) {}

// If the argument bit is set, treat the argument as an immediate,
// if not, the argument is loaded from the script VM's RAM.
int FieldScriptArgument1(int index, int mask) {
    if ((mask & FIELD_SCRIPT_ARG1_IMMEDIATE) == 0) {
        return FieldScriptVMGetVariableValue(
            FieldScriptVMGetInstructionArgument(index) & 0xFFFF
        ); 
    }
    return FieldScriptVMGetInstructionArgumentS16(index);
}

int FieldScriptArgument2(int index, int mask) {
    if ((mask & FIELD_SCRIPT_ARG2_IMMEDIATE) == 0) {
        return FieldScriptVMGetVariableValue(
            FieldScriptVMGetInstructionArgument(index) & 0xFFFF
        ); 
    }
    return FieldScriptVMGetInstructionArgumentS16(index);
}

int FieldScriptArgument3(int index, int mask) {
    if ((mask & FIELD_SCRIPT_ARG3_IMMEDIATE) == 0) {
        return FieldScriptVMGetVariableValue(
            FieldScriptVMGetInstructionArgument(index) & 0xFFFF
        ); 
    }
    return FieldScriptVMGetInstructionArgumentS16(index);
}

int FieldScriptArgument4(int index, int mask) {
    if ((mask & FIELD_SCRIPT_ARG4_IMMEDIATE) == 0) {
        return FieldScriptVMGetVariableValue(
            FieldScriptVMGetInstructionArgument(index) & 0xFFFF
        ); 
    }
    return FieldScriptVMGetInstructionArgumentS16(index);
}

int FieldScriptArgument5(int index, int mask) {
    if ((mask & FIELD_SCRIPT_ARG5_IMMEDIATE) == 0) {
        return FieldScriptVMGetVariableValue(
            FieldScriptVMGetInstructionArgument(index) & 0xFFFF
        ); 
    }
    return FieldScriptVMGetInstructionArgumentS16(index);
}

int FieldScriptArgument6(int index, int mask) {
    if ((mask & FIELD_SCRIPT_ARG6_IMMEDIATE) == 0) {
        return FieldScriptVMGetVariableValue(
            FieldScriptVMGetInstructionArgument(index) & 0xFFFF
        ); 
    }
    return FieldScriptVMGetInstructionArgumentS16(index);
}

int FieldScriptArgument7(int index, int mask) {
    if ((mask & FIELD_SCRIPT_ARG7_IMMEDIATE) == 0) {
        return FieldScriptVMGetVariableValue(
            FieldScriptVMGetInstructionArgument(index) & 0xFFFF
        ); 
    }
    return FieldScriptVMGetInstructionArgumentS16(index);
}

int FieldScriptArgument8(int index, int mask) {
    if ((mask & FIELD_SCRIPT_ARG8_IMMEDIATE) == 0) {
        return FieldScriptVMGetVariableValue(
            FieldScriptVMGetInstructionArgument(index) & 0xFFFF
        ); 
    }
    return FieldScriptVMGetInstructionArgumentS16(index);
}

void FieldScriptVMHandlerRandVariable(void) {
    int nValue;

    nValue = SCRIPT_IMM_ARG(1);
    FieldScriptMemoryWriteU16(nValue, rand());
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerMulVariableWithRand(void) {
    int nValue;
    int nRandom;
    int nArgument1;

    nRandom = rand();
    nArgument1 = FieldScriptVMGetArgument(3);
    nValue = (nRandom * (nArgument1 + 1)) >> 0xF;
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptVMHandlerRShiftVariable(void) {
    int nVariableValue;
    int nArgument;
    
    nArgument = SCRIPT_IMM_ARG(1);
    nVariableValue = FieldScriptVMGetVariableValue(nArgument);
    nVariableValue >>= FieldScriptVMGetArgument(3);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nVariableValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptVMHandlerLShiftVariable(void) {
    int nVariableValue;
    int nArgument;

    nArgument = SCRIPT_IMM_ARG(1);
    nVariableValue = FieldScriptVMGetVariableValue(nArgument);
    nVariableValue <<= FieldScriptVMGetArgument(3);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nVariableValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptVMHandlerIncVariable(void) {
    int nValue;

    nValue = FieldScriptVMGetVariableValue(SCRIPT_IMM_ARG(1)) + 1;
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerDecVariable(void) {
    int nValue;

    nValue = FieldScriptVMGetVariableValue(SCRIPT_IMM_ARG(1)) - 1;
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerVariableUnsetBit(void) {
    int nVariableValue;
    int nBit;

    nVariableValue = FieldScriptVMGetVariableValue(SCRIPT_IMM_ARG(1));
    nBit = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
    nVariableValue = nVariableValue & ~(1 << nBit);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nVariableValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerVariableXOR(void) {
    int nVariableValue;
    int nArgument;

    nVariableValue = FieldScriptVMGetVariableValue(SCRIPT_IMM_ARG(1));
    nArgument = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
    nVariableValue = nVariableValue ^ nArgument;
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nVariableValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerVariableOR(void) {
    int nVariableValue;
    int nArgument;

    nVariableValue = FieldScriptVMGetVariableValue(SCRIPT_IMM_ARG(1));
    nArgument = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
    nVariableValue = nVariableValue | nArgument;
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nVariableValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerVariableAND(void) {
    int nVariableValue;
    int nArgument;

    nVariableValue = FieldScriptVMGetVariableValue(SCRIPT_IMM_ARG(1));
    nArgument = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
    nVariableValue = nVariableValue & nArgument;
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nVariableValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerVariableSetBit(void) {
    int nVariableValue;
    int nBit;

    nVariableValue = FieldScriptVMGetVariableValue(SCRIPT_IMM_ARG(1));
    nBit = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
    nVariableValue |= (1 << nBit);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nVariableValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerVariableMul(void) {
    int nVariableValue;
    int nArgument;

    nVariableValue = FieldScriptVMGetVariableValue(SCRIPT_IMM_ARG(1));
    nArgument = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
    nVariableValue = nVariableValue * nArgument;
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nVariableValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerVariableDiv(void) {
    int nVariableValue;
    int nArgument;
    int nVariableAddress;

    nVariableValue = FieldScriptVMGetVariableValue(SCRIPT_IMM_ARG(1));
    nArgument = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
    
    // Handle division by zero
    if (nArgument == 0) {
        nArgument = 1;
    }

    nVariableValue /= nArgument;
    nVariableAddress = SCRIPT_IMM_ARG(1);
    FieldScriptMemoryWriteU16(nVariableAddress, nVariableValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerVariableSub(void) {
    int nVariableValue;
    int nArgument;

    nVariableValue = FieldScriptVMGetVariableValue(SCRIPT_IMM_ARG(1));
    nArgument = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
    nVariableValue -= nArgument;
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nVariableValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerVariableAdd(void) {
    int nVariableValue;
    int nArgument;

    nVariableValue = FieldScriptVMGetVariableValue(SCRIPT_IMM_ARG(1));
    nArgument = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
    nVariableValue += nArgument;
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), nVariableValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerVariableSetFalse(void) {
    int nVariableAddress;

    nVariableAddress = SCRIPT_IMM_ARG(1);
    FieldScriptMemoryWriteU16(nVariableAddress, 0x0);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerVariableSetTrue(void) {
    int nVariableAddress;

    nVariableAddress = SCRIPT_IMM_ARG(1);
    FieldScriptMemoryWriteU16(nVariableAddress, 0x1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerVariableAssign(void) {
    int nVariableAddress;
    int nValue;

    nVariableAddress = SCRIPT_IMM_ARG(1);
    nValue = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
    FieldScriptMemoryWriteU16(nVariableAddress, nValue);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}
