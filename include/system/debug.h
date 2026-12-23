#ifndef _XENO_DEBUG_H
#define _XENO_DEBUG_H

#define SYSTEM_PC_HARDDRIVE 0

// The debug library at 0x80281000 and up, which is not part of the retail image
extern void func_802815B0(void);
extern void func_80281B00(const char* pName);
extern void func_80284EA4(void);

#endif
