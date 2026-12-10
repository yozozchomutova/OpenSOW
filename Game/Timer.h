// Timer.h - high-resolution timing through SDL3
#pragma once
#include "Platform.h"

// Microseconds since SDL started (monotonic)
inline unsigned long long SowTimeUs() { return SDL_GetTicksNS() / 1000ull; }

// Milliseconds, drop-in for timeGetTime() (wraps like a DWORD)
inline DWORD SowTimeMs() { return (DWORD)SDL_GetTicks(); }

// Precise sleep (high-resolution timer on Windows)
inline void SowSleepUs(long long us)
{
    if (us > 0) SDL_DelayNS((Uint64)us * 1000ull);
}
