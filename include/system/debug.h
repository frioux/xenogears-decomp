#ifndef _XENO_DEBUG_H
#define _XENO_DEBUG_H

#define SYSTEM_PC_HARDDRIVE 0

// The field_debug overlay, which FieldMain loads only when the game runs from a PC hard drive
extern void FieldDebugTransformActorBox(void);
extern void FieldDebugRecordTime(const char* pName);
extern void FieldDebugMoveCameraWithMouse(void);

#endif
