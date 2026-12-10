// Timer.h – high-resolution timing (replaces WinMM timeGetTime/timeBeginPeriod).
// QueryPerformanceCounter for time, a high-resolution waitable timer for sleeping.
#pragma once
#include <windows.h>

// Microseconds since an arbitrary start point (monotonic).
inline unsigned long long SowTimeUs()
{
    static LARGE_INTEGER s_freq;
    if (!s_freq.QuadPart) QueryPerformanceFrequency(&s_freq);
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return (unsigned long long)(c.QuadPart / s_freq.QuadPart) * 1000000ull +
           (unsigned long long)(c.QuadPart % s_freq.QuadPart) * 1000000ull / s_freq.QuadPart;
}

// Milliseconds, drop-in for timeGetTime() (wraps the same way as a DWORD).
inline DWORD SowTimeMs() { return (DWORD)(SowTimeUs() / 1000ull); }

// Precise sleep. Uses a high-resolution waitable timer (Windows 10 1803+) so no
// global timeBeginPeriod(1) is needed; falls back to Sleep on older systems.
inline void SowSleepUs(long long us)
{
    if (us <= 0) return;
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
    static HANDLE s_timer = CreateWaitableTimerExW(NULL, NULL,
        CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (s_timer) {
        LARGE_INTEGER due;
        due.QuadPart = -us * 10;                       // relative, 100 ns units
        if (SetWaitableTimer(s_timer, &due, 0, NULL, NULL, FALSE)) {
            WaitForSingleObject(s_timer, INFINITE);
            return;
        }
    }
    Sleep((DWORD)((us + 999) / 1000));
}
