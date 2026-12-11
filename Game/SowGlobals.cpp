// SowGlobals.cpp – definitions of the original game's global variables.
#include "SowGlobals.h"

SowOptions g_opt;

bool     g_bStarted      = false;
std::string  g_strCDRoot;
bool     g_bHighDetail   = true;
bool     g_bFlag_70D75D  = false;

unsigned long long g_dwStartTime = 0;

int      g_gameState     = 0;
int      g_prevSelection = -1;
bool     g_49FBAC        = false;
bool     g_71CEFB        = false;
int      g_525544        = 0;
int      g_curProfile    = 0;
bool     g_dedicated     = false;
// defaults as set
#define SOW_DEFAULT_SETTINGS { 0, true, true, {0,0}, 0, true, true, {0,0}, 3, 5, 640, 480 }
SowSettings g_settings[3] = { SOW_DEFAULT_SETTINGS, SOW_DEFAULT_SETTINGS, SOW_DEFAULT_SETTINGS };
int         g_ticks = 1;
int         g_tickRing[TICK_RING];
int         g_tickPhase;
int         g_clockSec, g_clockTick, g_clockTotal;
int         g_playerStats[3][32];

SowFont* g_hFontCourier16  = NULL;
SowFont* g_hFontCourier14  = NULL;
SowFont* g_hFontArial12    = NULL;
SowFont* g_hFontCourier12  = NULL;
SowFont* g_hFontSans15     = NULL;
SowFont* g_hFontSans15Bold = NULL;

bool   g_bFrameReady = false;

BYTE*  g_pGeneric    = NULL;
WORD*  g_pRandom     = NULL;
long   g_genericSize = 0;
int    g_randomPos   = 0;

SowSurface* g_pBackBuffer    = NULL;
SowSurface* g_pStoreBuffer0  = NULL;
SowSurface* g_pCursorStore   = NULL;
SowSurface* g_pHwCursorStore = NULL;
int    g_pixelFormat = 2;
int    g_screenW = 0, g_screenH = 0;
BYTE*  g_pScreenBuf1 = NULL;
BYTE*  g_pScreenBuf2 = NULL;

SowMouse             g_mouse     = { 320, 240 };
int                  g_cursorVariant = 0;
int                  g_cursorFrame = 0;
void SetGameCursorVariant(int variant)
{
    if (variant < 0 || variant > 18) variant = 0;
    if (variant != g_cursorVariant) { g_cursorVariant = variant; g_cursorFrame = 0; }
}
BYTE                 g_keys[256] = {};
