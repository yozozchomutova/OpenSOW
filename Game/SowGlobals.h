// SowGlobals.h
// Global variables of the original game, named. Original addresses in comments.
#pragma once
#include "SowCommon.h"

// ---- application ----
extern bool     g_bStarted;
extern std::string  g_strCDRoot;     // (CD root); here: the OpenSOWData folder, trailing '\'
extern bool     g_bHighDetail;
extern bool     g_bFlag_70D75D;      // 1 = force "no flip chain"

// ---- timing ----
extern unsigned long long g_dwStartTime; // (now SowTimeUs microseconds, was timeGetTime ms)

// ---- state ----
extern int      g_gameState;
extern int      g_prevSelection;
extern bool     g_49FBAC;
extern bool     g_71CEFB;
extern int      g_525544;
extern int      g_curProfile;
extern bool     g_dedicated;         // dedicated server: no window, sound or input
extern bool     g_remoteSim;         // multiplayer client: the server makes and removes objects (NetSync.h)
extern int      g_ticks;             // 1/60 s game ticks elapsed last frame (UpdateTicks)
// The tick ring: entry t is the phase 0..59 of this frame's tick t
// phase 0 = the first tick of a game second (runs the economy only then)
enum { TICK_RING = 64 };
extern int      g_tickRing[TICK_RING];
extern int      g_tickPhase;         // phase of the next tick, 0..59
extern int      g_clockSec;          // game seconds  (the previous frame's)
extern int      g_clockTick;         // ticks in the second (previous)
extern int      g_clockTotal;        // ticks since the start (previous)
// Per-player counters, + player * 0x80 (0x78 bytes from +0x04 cleared by LoadMission)
enum { STAT_BUILDINGS = 1,           // +0x04 buildings started (CreateUnit, not instant)
       STAT_BUILDINGS_LOST = 2,      // +0x08 buildings whose destruction sequence ended
       STAT_UNITS = 3,               // +0x0C
       STAT_UNITS_LOST = 4,          // +0x10 units removed by the unit step
       STAT_SENTRIES = 5,            // +0x14 sentries started
       STAT_SENTRIES_LOST = 6 };     // +0x18
extern int      g_playerStats[3][32];

// Game settings edited by the Options screen and saved in "State of War.cfg".
// One per profile + profile*0x20; a CObject
// Serialize, defaults).
struct SowSettings
{
    DWORD vtbl;                      // +0x00
    bool  radar;                     // +0x04  GRAFIKA / RADAR
    BYTE  shakes;                    // +0x05  GRAFIKA / OTŘESY, screen shake strength 0..10
    BYTE  _pad6[2];
    int   clouds;                    // +0x08  GRAFIKA / MRAKY 0..4 (0/13/32/45/70 clouds)
    bool  hwCursor;                  // +0x0C  DOPLŇKY / HW KURSOR
    bool  vblank;                    // +0x0D  DOPLŇKY / VBLANK
    BYTE  _padE[2];
    int   mouseScroll;               // +0x10  DOPLŇKY / ROLOVÁNÍ MYŠÍ 0..10
    int   keyScroll;                 // +0x14  DOPLŇKY / ROLOVÁNÍ KLÁVES 0..10
    int   width;                     // +0x18  GRAFIKA / ROZLIŠENÍ 640/800/1024
    int   height;                    // +0x1C  480/600/768
};
static_assert(sizeof(SowSettings) == 0x20, "SowSettings layout");
extern SowSettings g_settings[3];

// ---- fonts ----
extern SowFont* g_hFontCourier16;
extern SowFont* g_hFontCourier14;
extern SowFont* g_hFontArial12;
extern SowFont* g_hFontCourier12;
extern SowFont* g_hFontSans15;
extern SowFont* g_hFontSans15Bold;

// ---- frame ----
extern bool   g_bFrameReady;

// ---- data files ----
extern BYTE*  g_pGeneric;
extern WORD*  g_pRandom;
extern long   g_genericSize;
extern int    g_randomPos;

// ---- render surfaces (were DirectDraw; shown by Renderer) ----
extern SowSurface* g_pBackBuffer;   // "BackBuffer" (render target)
extern SowSurface* g_pStoreBuffer0; // "StoreBuffer[0]"
extern SowSurface* g_pCursorStore;  // "CursorStoreBuffer"
extern SowSurface* g_pHwCursorStore;// "HarwareCursorStoreBuffer"
extern int    g_pixelFormat;         // 1 = RGB555, 2 = RGB565
extern int    g_screenW, g_screenH;
extern BYTE*  g_pScreenBuf1;         // (h+26)*w+100 bytes
extern BYTE*  g_pScreenBuf2;

// ---- input (SDL3) ----

// Mouse as the menus read it. In the original this lives in the current profile
// (+ profile*0x338): +0x38 x, +0x3C y, +0x0A "clicked this frame".
struct SowMouse
{
    int  x, y;
    bool down;          // left button held
    bool clicked;       // left button went down this frame
    bool released;      // left button went up this frame (+0x0B)
    bool rdown;         // right button held (+0x18)
    bool rclicked;      // right button went down this frame (+0x1A)
    bool rreleased;     // right button went up this frame (+0x1B)
    int  dx, dy;        // motion this frame (args 1 / 2)
    int  wheel;         // NOT original: wheel notches this frame (+ = up)
};
extern SowMouse g_mouse;
// cursor.ps6: 19 variants, eight animation frames per variant.
extern int g_cursorVariant;
extern int g_cursorFrame;
void SetGameCursorVariant(int variant);
extern BYTE     g_keys[256];         // key states (DIK_* scan codes, Input.cpp) (profile +0x64; +0x65 = DIK_ESCAPE)
