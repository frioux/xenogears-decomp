#ifndef _INCLUDE_ASM_H
#define _INCLUDE_ASM_H

/* ASM_SOURCE(FOLDER, NAME): the function is assembly in the original too, and FOLDER/NAME.s
   in this repo is its source. Unlike an INCLUDE_ASM stub, which borrows splat's disassembly
   until the function is decompiled, it is part of every build mode. */
#if !defined(SPLAT) && !defined(M2CTX) && !defined(PERMUTER)

        /* Wrapped in a function because cc1 emits file-scope asm before all code; maspsx
           drops the wrapper by its name. */
        #define ASM_SOURCE(FOLDER, NAME)                                                     \
        void __maspsx_include_asm_hack_##NAME() { \
                __asm__( \
                    ".text # maspsx-keep \n" \
                    "\t.align\t2 # maspsx-keep\n" \
                    "\t.set noreorder # maspsx-keep\n" \
                    "\t.set noat # maspsx-keep\n" \
                    ".include \""FOLDER"/"#NAME".s\" # maspsx-keep\n" \
                    "\t.set reorder # maspsx-keep\n" \
                    "\t.set at # maspsx-keep\n" \
                ); \
            }

        __asm__(".include \"macro.inc\"\n"
                "\t.set\treorder\n"
                "\t.set\tat\n");

#else
        #define ASM_SOURCE(FOLDER, NAME)
#endif

/* INCLUDE_ASSET(SECTION, TYPE, NAME, FILE, OFFSET, SIZE): NAME is game data, so no value of it
   is written here: the bytes come at build time out of FILE, a binary extracted from the user's
   disc (gitignored). The line sits where the definition would, in address order; declare NAME
   `extern` beside it. Like ASM_SOURCE it is part of every build mode, and wrapped likewise. */
#if !defined(SPLAT) && !defined(M2CTX) && !defined(PERMUTER)
        #define INCLUDE_ASSET(SECTION, TYPE, NAME, FILE, OFFSET, SIZE)                       \
        void __maspsx_include_asm_hack_##NAME() { \
                __asm__( \
                    ".section " #SECTION " # maspsx-keep\n" \
                    "\t.align\t2 # maspsx-keep\n" \
                    "\t.globl\t" #NAME " # maspsx-keep\n" \
                    "\t.type\t" #NAME ", @" #TYPE " # maspsx-keep\n" \
                    #NAME ": # maspsx-keep\n" \
                    "\t.incbin \"" FILE "\", " #OFFSET ", " #SIZE " # maspsx-keep\n" \
                    "\t.size\t" #NAME ", " #SIZE " # maspsx-keep\n" \
                    ".section .text # maspsx-keep\n" \
                ); \
            }
#else
        #define INCLUDE_ASSET(SECTION, TYPE, NAME, FILE, OFFSET, SIZE)
#endif

#if !defined(SPLAT) && !defined(M2CTX) && !defined(PERMUTER) && !defined(SKIP_ASM)

        #ifndef INCLUDE_ASM
                #define INCLUDE_ASM(FOLDER, NAME) ASM_SOURCE(FOLDER, NAME)
        #endif

        #ifndef INCLUDE_RODATA
                /* For a rodata symbol no stub of the unit references, in address
                   order between the stubs. It is wrapped in a function like
                   INCLUDE_ASM because cc1 emits file-scope asm before all code. */
                #define INCLUDE_RODATA(FOLDER, NAME)                                                 \
                void __maspsx_include_asm_hack_##NAME() { \
                        __asm__( \
                            ".section .rodata # maspsx-keep\n" \
                            "\t.include \""FOLDER"/"#NAME".s\" # maspsx-keep\n" \
                            ".section .text # maspsx-keep\n" \
                        ); \
                    }
        #endif

#else
        #ifndef INCLUDE_ASM
                #define INCLUDE_ASM(FOLDER, NAME)
        #endif
        #ifndef INCLUDE_RODATA
                #define INCLUDE_RODATA(FOLDER, NAME)
        #endif
#endif

#endif
