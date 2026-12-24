// Replaces include/psyq/sys/types.h in a portable build: compile with -include of this
// file, so that its include guard keeps the original out (an include path alone is not
// enough, since include/types.h finds its neighbour first). The only change that matters: u_long is 32 bits, as on the
// PlayStation, so that the packet types of psyq/libgpu.h keep their layout on an LP64
// host. size_t is left to the host's <stddef.h>.
#ifndef _SYS_TYPES_H
#define _SYS_TYPES_H

typedef unsigned char u_char;
typedef unsigned short u_short;
typedef unsigned int u_int;
typedef unsigned int u_long;
typedef unsigned short ushort;
typedef unsigned int uint;

#endif
