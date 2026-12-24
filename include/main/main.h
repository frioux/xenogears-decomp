#ifndef _XENO_MAIN_H
#define _XENO_MAIN_H

#define NUM_GAME_STATE_OVERLAYS 0x7

#define ERR_KERNEL 0x80

// Game states, the argument of ChangeGameState and LoadGameStateOverlay and the
// index of g_MainGameStates and g_GameStateOverlayArchiveOffsets. Entry 0 runs
// KernelMenuMain; KernelMenuUpdate prints the names of the other six in this
// order and enters choice + 1.
#define GAME_STATE_KERNEL_MENU 0
#define GAME_STATE_FIELD 1
#define GAME_STATE_BATTLE 2
#define GAME_STATE_WORLD_MAP 3
#define GAME_STATE_BATTLING 4
#define GAME_STATE_MENU 5
#define GAME_STATE_MOVIE 6

typedef struct {
    void (*pFnMain)(void);
    // MainLoop clears the words after pMemStart up to and including pHeapStart, the
    // overlay's bss (for a state with no overlay, the exe's), and starts the heap above it
    void* pMemStart;
    void* pHeapStart;
    int hasOverlay;
} MainGameState;

extern void* g_MainGameStateOverlayBuffer;
extern const MainGameState g_MainGameStates[];

extern int g_GameStateOverlayArchiveOffsets[NUM_GAME_STATE_OVERLAYS];

extern void ClearMemory(u32* pStart, u32* pEnd);
extern void MainLoop(int) __attribute__((noreturn));
extern void GameHandleError(unsigned int errorCode, unsigned int sourceAddress) __attribute__((noreturn));


#endif