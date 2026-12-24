// What the equivalents under portable/ need from the platform they are built for.
// portable/test/support.c is the test harness's implementation.
#ifndef PORTABLE_PORT_H
#define PORTABLE_PORT_H

#include <stddef.h>

// common.h's offsetof casts through the PlayStation's size_t; the host's replaces it
#undef offsetof
#include "common.h"
#undef offsetof
#define offsetof(type, member) __builtin_offsetof(type, member)

// The 24-bit value that stands for a packet in an ordering table entry or a packet tag
// (on the PlayStation, the low 24 bits of its address). Whatever walks the ordering
// table must map it back.
u32 PortLinkAddress(const void* p);

// The 1 KB of fast RAM at 0x1F800000. Some routines take tables from it.
extern u8* g_PortScratchpad;

#endif
