// GameFrame.cpp - the game window: init, tick, shutdown, display modes and input
#include "GameFrame.h"
#include "Timer.h"
#include "RawInput.h"
#include "Renderer.h"
#include "OpenSOWApp.h"
#include "SowGlobals.h"
#include "Sound.h"
#include "States.h"
#include "CoreInit.h"
#include "SpritePack.h"
#include "LevelMap.h"
#include "KeyBindings.h"
#include "JpegLoader.h"
#include <vector>
#include <initializer_list>

template <class T> static void SafeRelease(T*& p) { if (p) { p->Release(); p = NULL; } }

static bool IsAnyOf(int v, std::initializer_list<int> list)
{
    for (int x : list) if (x == v) return true;
    return false;
}

// ---------------------------------------------------------------------------
// OS cursor: hidden over the game window, the game draws its own
// ---------------------------------------------------------------------------

static bool s_osCursorHidden;

static bool CursorOverWindow(HWND window)
{
    POINT pt;
    if (!::GetCursorPos(&pt)) return false;
    HWND under = ::WindowFromPoint(pt);
    return under == window || (under && ::IsChild(window, under));
}

// ShowCursor is a counter: drive it to the wanted side of zero once
static void SetOsCursorHidden(bool hide)
{
    if (hide == s_osCursorHidden) return;
    for (int i = 0; i < 32 && (hide ? ::ShowCursor(FALSE) >= 0 : ::ShowCursor(TRUE) < 0); ++i) {}
    s_osCursorHidden = hide;
}

// ---------------------------------------------------------------------------
// Window
// ---------------------------------------------------------------------------

LRESULT CALLBACK CGameFrame::WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    CGameFrame* self = (CGameFrame*)GetWindowLongPtrA(h, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        self = (CGameFrame*)((CREATESTRUCTA*)lp)->lpCreateParams;
        self->m_hWnd = h;
        SetWindowLongPtrA(h, GWLP_USERDATA, (LONG_PTR)self);
    }
    if (!self) return DefWindowProcA(h, msg, wp, lp);
    LRESULT r = self->HandleMessage(msg, wp, lp);
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrA(h, GWLP_USERDATA, 0);
        self->m_hWnd = NULL;
        PostQuitMessage(0);                          // ends Run()
    }
    return r;
}

LRESULT CGameFrame::HandleMessage(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ACTIVATEAPP: OnActivateApp(wp != 0); return 0;
    case WM_ERASEBKGND:  return TRUE;
    case WM_SYSCOMMAND:  if (!OnSysCommand((UINT)wp)) return 0; break;
    case WM_DESTROY:     Shutdown(); return 0;
    case WM_CHAR:        OnStateChar((UINT)wp); break;   // save names / chat
    case WM_HELP:        return TRUE;                    // F1 is the in-game shortcut card
    case WM_INPUT:       RawInput_OnInput(lp); break;    // DefWindowProc must still see it
    }
    return DefWindowProcA(m_hWnd, msg, wp, lp);
}

CGameFrame::CGameFrame()
{
    SetOsCursorHidden(true);                         // before the window is shown
    static const char* kClass = "SOWGameFrame";
    static bool s_registered;
    if (!s_registered) {
        WNDCLASSEXA wc = { sizeof wc };
        wc.style         = CS_BYTEALIGNCLIENT | CS_BYTEALIGNWINDOW;
        wc.lpfnWndProc   = WndProc;
        wc.hInstance     = theApp.m_hInstance;
        wc.hCursor       = ::LoadCursor(NULL, IDC_ARROW);
        wc.hIcon         = theApp.LoadIcon(128);
        wc.lpszClassName = kClass;
        RegisterClassExA(&wc);
        s_registered = true;
    }
    Display_Load();
    KeyBind_Load();
    // created hidden, ApplyDisplay sets style, size and mode
    CreateWindowExA(0, kClass, "OpenSOW", WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX, 0, 0, 640, 480,
                    NULL, NULL, theApp.m_hInstance, this);
}

// ---------------------------------------------------------------------------
// Init / shutdown
// ---------------------------------------------------------------------------

SowFrame g_sprCursor[200];
SowFrame g_sprSmallI[100], g_sprSmallO[100];
SowFrame g_sprMediumI[100], g_sprMediumO[100];
SowFrame g_sprBigI[100], g_sprBigO[100];
SowFrame g_sprMsgI[100], g_sprMsgO[100];
SowFrame g_sprFont02Dark[100], g_sprFont02Light[100];
SowFrame g_sprFontMsg2[100];
SowFrame g_sprBriefS[100], g_sprBriefB[100];

static bool LoadSpriteFonts()
{
    static const struct { const char* name; SowFrame* frames; int max; } kSets[] = {
        { "cursor",                             g_sprCursor,      200 },
        { "extras\\fonts\\small_i.msk",         g_sprSmallI,      100 },
        { "extras\\fonts\\small_o.msk",         g_sprSmallO,      100 },
        { "extras\\fonts\\medium_i.msk",        g_sprMediumI,     100 },
        { "extras\\fonts\\medium_o.msk",        g_sprMediumO,     100 },
        { "extras\\fonts\\big_i.msk",           g_sprBigI,        100 },
        { "extras\\fonts\\big_o.msk",           g_sprBigO,        100 },
        { "extras\\fonts\\msg_i.msk",           g_sprMsgI,        100 },
        { "extras\\fonts\\msg_o.msk",           g_sprMsgO,        100 },
        { "extras\\fonts\\font02_dark",         g_sprFont02Dark,  100 },
        { "extras\\fonts\\font02_light",        g_sprFont02Light, 100 },
        { "extras\\fonts\\font_msg2",           g_sprFontMsg2,    100 },
        { "extras\\fonts\\font_briefing_small", g_sprBriefS,      100 },
        { "extras\\fonts\\font_briefing_big",   g_sprBriefB,      100 },
    };
    for (const auto& s : kSets)
        if (!LoadPs6(s.name, s.frames, s.max)) return false;
    return true;
}

static void CreateGdiFonts()
{
    static const struct { HFONT* font; int h; int weight; const char* face; } kFonts[] = {
        { &g_hFontCourier16,  16, FW_NORMAL, "Courier New CE" },
        { &g_hFontCourier14,  14, FW_NORMAL, "Courier New CE" },
        { &g_hFontArial12,    12, FW_NORMAL, "Arial CE" },
        { &g_hFontCourier12,  12, FW_NORMAL, "Courier New CE" },
        { &g_hFontSans15,     15, FW_NORMAL, "MS Sans Serif" },
        { &g_hFontSans15Bold, 15, FW_BOLD,   "MS Sans Serif" },
    };
    for (const auto& f : kFonts)
        *f.font = CreateFontA(f.h, 0, 0, 0, f.weight, 0, 0, 0, EASTEUROPE_CHARSET, 0, 0, 3, 2, f.face);
}

bool CGameFrame::Init()
{
    QueryTimerCaps();
    if (!InitCore()) return false;
    if (FAILED(CoInitialize(NULL))) return FatalError("Cannot initialize COM library");

    ApplyDisplay();
    if (!UpdateRenderSize()) return false;
    char gpu[256] = {};
    GetPrivateProfileStringA("Display", "Gpu", "", gpu, sizeof gpu, SowIniPath());
    Gfx::SetAdapter(gpu);                            // chosen in the launcher
    Gfx::Init(m_hWnd);                               // GDI present when it fails
    ResetFrameEvent();

    if (!LoadSpriteFonts()) return false;
    CreateGdiFonts();

    ::SetActiveWindow(m_hWnd);
    SetFocus();
    ::SetForegroundWindow(m_hWnd);

    g_Sound.Init(m_hWnd);                            // not fatal
    if (!RawInput_Init(m_hWnd)) return FatalError("Cannot register the keyboard and mouse (Raw Input)");
    RawInput_SetExclusive(m_hWnd, false);

    g_prevSelection = -1;
    SetGameState(3);
    return true;
}

void CGameFrame::Shutdown()
{
    if (m_shutDown) return;
    m_shutDown = true;
    SetOsCursorHidden(false);
    SowLog("Shutdown");

    RestoreDesktopMode();
    RawInput_Shutdown();
    Gfx::Shutdown();
    ShutdownCore();
    g_Sound.Release();

    SafeRelease(g_pStoreBuffer0);
    SafeRelease(g_pCursorStore);
    SafeRelease(g_pHwCursorStore);
    SafeRelease(g_pBackBuffer);
    free(g_pScreenBuf1); g_pScreenBuf1 = NULL;
    free(g_pScreenBuf2); g_pScreenBuf2 = NULL;

    for (HFONT* f : { &g_hFontCourier16, &g_hFontCourier14, &g_hFontArial12,
                      &g_hFontCourier12, &g_hFontSans15, &g_hFontSans15Bold })
        if (*f) { DeleteObject(*f); *f = NULL; }
    CoUninitialize();
}

// ---------------------------------------------------------------------------
// Render surfaces: one resolution everywhere, menus draw unscaled into it
// ---------------------------------------------------------------------------

bool CGameFrame::UpdateRenderSize()
{
    const int w = g_resList[g_displayRes].w, h = g_resList[g_displayRes].h;
    if (w == g_screenW && h == g_screenH && g_pBackBuffer) return true;

    ResetFrameEvent();
    g_screenW = w;
    g_screenH = h;

    // two software screen buffers (depth / shadow masks)
    const size_t bufSize = (size_t)(h + 26) * w + 100;
    free(g_pScreenBuf1); free(g_pScreenBuf2);
    g_pScreenBuf1 = (BYTE*)calloc(1, bufSize);
    g_pScreenBuf2 = (BYTE*)calloc(1, bufSize);

    SafeRelease(g_pStoreBuffer0);
    SafeRelease(g_pCursorStore);
    SafeRelease(g_pHwCursorStore);
    SafeRelease(g_pBackBuffer);

    g_pixelFormat = 2;                               // RGB565
    BuildColorTables();
    g_pCursorStore   = CreateOffscreenSurface(64, 64, "CursorStoreBuffer");
    g_pHwCursorStore = CreateOffscreenSurface(64, 64, "HarwareCursorStoreBuffer");
    g_pBackBuffer    = CreateOffscreenSurface(w, h, "BackBuffer");
    g_pStoreBuffer0  = CreateOffscreenSurface(w, h, "StoreBuffer[0]");
    if (!g_pBackBuffer) return GfxError("Cannot create the back buffer", E_OUTOFMEMORY);

    // map scroll limits follow the size (never negative)
    g_Map.m_maxScrollX = max(0, g_Map.m_w * MAP_CELL - g_screenW);
    g_Map.m_maxScrollY = max(0, g_Map.m_h * MAP_CELL - g_screenH);
    g_Map.m_dirty = 1;

    SetFrameEvent();
    return true;
}

// ---------------------------------------------------------------------------
// Display modes
// ---------------------------------------------------------------------------

const DisplayRes g_resList[] = {
    { 1280, 720 }, { 1366, 768 }, { 1600, 900 }, { 1920, 1080 }, { 1920, 1200 },
    { 2560, 1080 }, { 2560, 1440 }, { 3440, 1440 }, { 3840, 2160 },
};
const int g_numRes = sizeof g_resList / sizeof g_resList[0];
static const int kDefaultRes = 3;                    // 1920x1080
int  g_displayMode = DM_WINDOWED;
int  g_displayRes  = kDefaultRes;
int  g_advancerIdleSec = ADVANCER_IDLE_MIN;
int  g_uiLayout = UI_LAYOUT_ENGLISH;
bool g_pauseWhenMinimized = true;

const char* Display_ModeName(int mode)
{
    static const char* kNames[DM_COUNT] = { "Windowed", "Borderless", "Fullscreen" };
    return kNames[(unsigned)mode < DM_COUNT ? mode : 0];
}

void Display_Load()
{
    const CString ini = SowIniPath();
    auto get = [&](const char* sec, const char* key, int def) { return (int)GetPrivateProfileIntA(sec, key, def, ini); };
    g_displayMode = g_opt.displayMode >= 0 ? g_opt.displayMode : get("Display", "Mode", DM_WINDOWED);
    if ((unsigned)g_displayMode >= DM_COUNT) g_displayMode = DM_WINDOWED;
    const int w = get("Display", "Width", 1920), h = get("Display", "Height", 1080);
    g_displayRes = kDefaultRes;
    for (int i = 0; i < g_numRes; ++i)
        if (g_resList[i].w == w && g_resList[i].h == h) g_displayRes = i;
    g_advancerIdleSec = max((int)ADVANCER_IDLE_MIN, min((int)ADVANCER_IDLE_OFF, get("Game", "AdvancerIdleSec", ADVANCER_IDLE_MIN)));
    g_uiLayout = get("Game", "UILayout", UI_LAYOUT_ENGLISH) == UI_LAYOUT_CZECH ? UI_LAYOUT_CZECH : UI_LAYOUT_ENGLISH;
    g_pauseWhenMinimized = get("Game", "PauseWhenMinimized", 1) != 0;
}

void Display_Save()
{
    const CString ini = SowIniPath();
    auto put = [&](const char* sec, const char* key, int v) {
        char buf[16];
        sprintf(buf, "%d", v);
        WritePrivateProfileStringA(sec, key, buf, ini);
    };
    put("Display", "Mode", g_displayMode);
    put("Display", "Width", g_resList[g_displayRes].w);
    put("Display", "Height", g_resList[g_displayRes].h);
    put("Game", "AdvancerIdleSec", g_advancerIdleSec);
    put("Game", "UILayout", g_uiLayout);
    put("Game", "PauseWhenMinimized", g_pauseWhenMinimized ? 1 : 0);
}

void CGameFrame::RestoreDesktopMode()
{
    if (m_modeChanged) { ChangeDisplaySettingsA(NULL, 0); m_modeChanged = false; }
}

// Largest rectangle with the game's aspect ratio, centred in the client area
void CGameFrame::GetPresentRect(CRect& rc)
{
    CRect cl;
    GetClientRect(&cl);
    rc = cl;
    if (g_screenW <= 0 || g_screenH <= 0 || cl.IsRectEmpty()) return;
    if (cl.Width() == g_screenW && cl.Height() == g_screenH) return;
    int w = cl.Width(), h = MulDiv(w, g_screenH, g_screenW);
    if (h > cl.Height()) { h = cl.Height(); w = MulDiv(h, g_screenW, g_screenH); }
    rc.left = (cl.Width() - w) / 2;
    rc.top  = (cl.Height() - h) / 2;
    rc.right = rc.left + w;
    rc.bottom = rc.top + h;
}

// Captioned window with a w x h client area, shrunk to fit the desktop
void CGameFrame::FitWindowToScreen(int w, int h)
{
    const DWORD style = GetStyle();
    CRect frame(0, 0, 0, 0), work;
    AdjustWindowRect(&frame, style, FALSE);
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
    const int availW = work.Width() - frame.Width(), availH = work.Height() - frame.Height();
    if (w > availW) { h = MulDiv(h, availW, w); w = availW; }
    if (h > availH) { w = MulDiv(w, availH, h); h = availH; }
    CRect rc(0, 0, w, h);
    AdjustWindowRect(&rc, style, FALSE);
    SetWindowPos(HWND_NOTOPMOST, work.left + (work.Width() - rc.Width()) / 2,
                 work.top + (work.Height() - rc.Height()) / 2, rc.Width(), rc.Height(),
                 SWP_FRAMECHANGED | SWP_SHOWWINDOW);
}

// Windowed: captioned window. Borderless: popup over the monitor.
// Fullscreen: desktop switched to the resolution + popup over the monitor.
void CGameFrame::ApplyDisplay()
{
    if (!m_hWnd || m_applying) return;
    m_applying = true;
    const DisplayRes& r = g_resList[g_displayRes];

    RestoreDesktopMode();
    g_opt.windowed   = true;                         // input always uses the Windows cursor
    g_opt.borderless = g_displayMode != DM_WINDOWED;

    if (g_displayMode == DM_FULLSCREEN) {
        DEVMODEA dm = {};
        dm.dmSize = sizeof dm;
        dm.dmPelsWidth = r.w;
        dm.dmPelsHeight = r.h;
        dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
        LONG res = ChangeDisplaySettingsA(&dm, CDS_FULLSCREEN);
        if (res == DISP_CHANGE_SUCCESSFUL) m_modeChanged = true;
        else SowLog("ChangeDisplaySettings(%dx%d) failed (%ld) -> borderless", r.w, r.h, res);
    }

    if (g_displayMode == DM_WINDOWED) {
        ::SetWindowLongPtrA(m_hWnd, GWL_STYLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE);
        FitWindowToScreen(r.w, r.h);
    } else {
        MONITORINFO mi = { sizeof mi };
        GetMonitorInfoA(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTOPRIMARY), &mi);
        const CRect& m = mi.rcMonitor;
        ::SetWindowLongPtrA(m_hWnd, GWL_STYLE, WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE);
        SetWindowPos(HWND_TOP, m.left, m.top, m.Width(), m.Height(), SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
    RawInput_SetExclusive(m_hWnd, g_displayMode == DM_FULLSCREEN);

    if (g_pBackBuffer) UpdateRenderSize();
    m_applying = false;
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

// Windows cursor mapped into the (scaled, letterboxed) game image
void CGameFrame::UpdateMouse()
{
    const int oldX = g_mouse.x, oldY = g_mouse.y;
    POINT pt;
    GetCursorPos(&pt);
    ::ScreenToClient(m_hWnd, &pt);
    CRect dst;
    GetPresentRect(dst);
    if (dst.Width() > 0 && dst.Height() > 0) {
        pt.x = MulDiv(pt.x - dst.left, g_screenW, dst.Width());
        pt.y = MulDiv(pt.y - dst.top,  g_screenH, dst.Height());
    }
    g_mouse.x = max(0, min(g_screenW - 1, (int)pt.x));
    g_mouse.y = max(0, min(g_screenH - 1, (int)pt.y));

    const bool focused = ::GetForegroundWindow() == m_hWnd;
    bool down  = focused && (GetAsyncKeyState(VK_LBUTTON) & 0x8000);
    bool rdown = focused && (GetAsyncKeyState(VK_RBUTTON) & 0x8000);
    if (g_opt.mouseX >= 0) { g_mouse.x = g_opt.mouseX; g_mouse.y = g_opt.mouseY; down = false; }
    for (int i = 0; i < g_opt.numClicks; ++i)        // test hook: scripted clicks
        if (m_frames == g_opt.clicks[i].frame) {
            g_opt.mouseX = g_mouse.x = g_opt.clicks[i].x;
            g_opt.mouseY = g_mouse.y = g_opt.clicks[i].y;
            down = true;
        }

    g_mouse.dx = g_mouse.x - oldX;
    g_mouse.dy = g_mouse.y - oldY;
    g_mouse.wheel = RawInput_TakeWheel();
    g_mouse.clicked   = down && !g_mouse.down;
    g_mouse.released  = !down && g_mouse.down;
    g_mouse.down      = down;
    g_mouse.rclicked  = rdown && !g_mouse.rdown;
    g_mouse.rreleased = !rdown && g_mouse.rdown;
    g_mouse.rdown     = rdown;
    RawInput_Read(g_keys, NULL);
}

void CGameFrame::OnActivateApp(bool active)
{
    g_Sound.SetFocused(active || !g_pauseWhenMinimized);
    if (!active) {
        RawInput_Reset();                            // keys released in the background
        RawInput_SetExclusive(m_hWnd, false);
        if (m_modeChanged && !m_applying) {          // give the desktop back
            RestoreDesktopMode();
            ::ShowWindow(m_hWnd, SW_MINIMIZE);
        }
        SetOsCursorHidden(CursorOverWindow(m_hWnd));
        return;
    }
    if (g_displayMode == DM_FULLSCREEN && !m_modeChanged) ApplyDisplay();
    else RawInput_SetExclusive(m_hWnd, g_displayMode == DM_FULLSCREEN);
    SetOsCursorHidden(true);
    ResetTicks();
}

// Only these system commands pass; screen saver, monitor power, key menu... are swallowed
bool CGameFrame::OnSysCommand(UINT id)
{
    switch (id & 0xFFF0) {
    case SC_CLOSE: case SC_MAXIMIZE: case SC_MINIMIZE:
    case SC_NEXTWINDOW: case SC_PREVWINDOW: case SC_RESTORE:
        return true;
    case SC_MOVE:
        return !g_opt.borderless;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Game ticks: g_ticks = 1/60 s steps since the last frame
// ---------------------------------------------------------------------------

static int s_pacedTicks = 1;                         // set by PaceFrame

void ResetTicks()
{
    g_ticks = 1;
    g_tickPhase = 0;
    g_tickRing[0] = 0;                               // the first tick starts a second
    g_clockSec = g_clockTick = g_clockTotal = 0;
}

void UpdateTicks()
{
    g_dwStartTime = SowTimeUs();
    g_ticks = s_pacedTicks;                          // slots the pacer advanced (no drift)
    for (int t = 0; t < g_ticks && t < TICK_RING; ++t) {
        g_tickRing[t] = g_tickPhase;
        if (++g_tickPhase >= 60) g_tickPhase = 0;
    }
    if (g_gameState == 15) return;                   // pause stops the game clock
    g_clockTick += g_ticks;
    while (g_clockTick >= 60) { g_clockTick -= 60; ++g_clockSec; }
    g_clockTotal += g_ticks;
}

// 60 Hz pacing. With vsync the display paces (one tick per shown frame);
// otherwise a 1 ms timer. After a stall the game catches up at most 15 ticks.
static void PaceFrame()
{
    static bool s_init;
    static unsigned long long s_base, s_frame, s_lastVsync;
    s_pacedTicks = 1;
    if (Gfx::LastVsynced()) {
        const unsigned long long now = SowTimeUs();
        const long long dt = s_lastVsync ? (long long)(now - s_lastVsync) : 0;
        s_lastVsync = now;
        if (dt > 100000) s_pacedTicks = (int)min(dt * 60 / 1000000, 15LL);
        s_init = false;
        return;
    }
    s_lastVsync = 0;
    if (!s_init) { s_init = true; s_base = SowTimeUs(); s_frame = 0; }
    const unsigned long long target = s_base + (++s_frame * 1000000ull) / 60;
    const unsigned long long now = SowTimeUs();
    const long long wait = (long long)(target - now);
    if (wait > 0) SowSleepUs(wait);
    else if (wait < -100000) {                       // far behind: resync
        s_pacedTicks = (int)min(1 + -wait * 60 / 1000000, 15LL);
        s_base = now; s_frame = 0;
    }
}

// ---------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------

// 24-bit BMP of the back buffer (-shot)
static void SaveScreenshot(const char* path)
{
    SurfaceDesc sd = {};
    if (!g_pBackBuffer || !g_pBackBuffer->Lock(&sd)) return;
    const int w = g_screenW, h = g_screenH, stride = (w * 3 + 3) & ~3;
    BITMAPINFOHEADER bi = { sizeof bi, w, h, 1, 24 };
    BITMAPFILEHEADER bf = { 0x4D42, (DWORD)(sizeof bf + sizeof bi + stride * h), 0, 0, (DWORD)(sizeof bf + sizeof bi) };
    if (FILE* f = fopen(path, "wb")) {
        fwrite(&bf, sizeof bf, 1, f);
        fwrite(&bi, sizeof bi, 1, f);
        std::vector<BYTE> line(stride);
        for (int y = h - 1; y >= 0; --y) {
            const WORD* src = (const WORD*)((BYTE*)sd.lpSurface + y * sd.lPitch);
            for (int x = 0; x < w; ++x) {
                const WORD p = src[x];
                line[x * 3]     = (BYTE)((p & 31) << 3);
                line[x * 3 + 1] = (BYTE)(((p >> 5) & 63) << 2);
                line[x * 3 + 2] = (BYTE)(((p >> 11) & 31) << 3);
            }
            fwrite(line.data(), stride, 1, f);
        }
        fclose(f);
        SowLog("Screenshot saved: %s", path);
    }
    g_pBackBuffer->Unlock();
}

// Sprite cursor: cursor.ps6 has 8 animation frames per variant
void CGameFrame::DrawCursor()
{
    const int frameIndex = g_cursorVariant * 8 + g_cursorFrame;
    if (frameIndex < 0 || frameIndex >= 200 || !g_sprCursor[frameIndex]) return;
    // hotspot offset per cursor mode
    static const signed char kOff[19][2] = {
        { -12, -8 }, { -12, -8 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 },
        { 0, 0 }, { 0, 0 }, { -1, 0 }, { 0, 0 }, { -8, -6 }, { 8, -6 }, { 8, 7 },
        { -10, 7 }, { 0, 8 }, { -11, 0 }, { 9, 0 }, { 1, -8 } };
    const int mode = (unsigned)g_cursorVariant < 19 ? g_cursorVariant : 0;
    const int x = g_mouse.x - kOff[mode][0], y = g_mouse.y - kOff[mode][1];

    if (Gfx::Ready()) {                              // on top, left out of CaptureScene
        Gfx::BeginOverlay();
        Gfx::DrawSprite(g_sprCursor[frameIndex], x, y);
        return;
    }

    SurfaceDesc sd = {};
    if (!g_pBackBuffer || !g_pBackBuffer->Lock(&sd)) return;
    const int sx = g_scrollX, sy = g_scrollY;
    g_scrollX = g_scrollY = 0;                       // mouse coordinates are screen space
    DrawSprite(x, y, false, g_sprCursor[frameIndex], (WORD*)sd.lpSurface, sd.lPitch / 2);
    g_scrollX = sx; g_scrollY = sy;
    g_pBackBuffer->Unlock();
}

bool CGameFrame::Tick()
{
    if (!UpdateRenderSize()) return false;
    g_Sound.Update();
    UpdateMouse();
    RunStateHandler(GetGameState());

    const int state = GetGameState();
    if (Gfx::Ready() && !Gfx::HasDraws()) Gfx::DrawSurface(g_pBackBuffer);   // CPU-drawn state
    SetOsCursorHidden(CursorOverWindow(m_hWnd));
    if (g_sprCursor[0] && IsAnyOf(state, { 7, 12, 13, 14, 17, 18, 19, 20, 25, 26, 27, 28, 31 })) {
        static int animTicks;                        // 4 ticks per frame
        animTicks += max(0, g_ticks);
        while (animTicks >= 4) { animTicks -= 4; g_cursorFrame = (g_cursorFrame + 1) & 7; }
        if (state != 7) SetGameCursorVariant(0);     // state 7 sets it from the mouse handler
        DrawCursor();
    }
    Present();
    PaceFrame();
    UpdateTicks();

    if (g_opt.quitAfter && ++m_frames >= g_opt.quitAfter) {
        SowLog("-frames %d reached, quitting", g_opt.quitAfter);
        if (g_opt.shotPath) SaveScreenshot(g_opt.shotPath);
        RequestQuit();
    }
    return true;
}

// GPU path: queued draws, or the CPU back buffer as one layer. GDI is the fallback.
void CGameFrame::Present()
{
    if (!g_pBackBuffer) return;
    CRect cl, dst;
    GetClientRect(&cl);
    GetPresentRect(dst);
    GdiFlush();                                      // GDI text in the DIB must land first
    if (Gfx::Ready()) {
        if (!Gfx::HasDraws()) Gfx::DrawSurface(g_pBackBuffer);
        if (Gfx::Present(cl, dst, g_screenW, g_screenH, Gfx::SyncIntervalFor60(m_hWnd))) return;
    }
    HDC src;
    if (!g_pBackBuffer->GetDC(&src)) return;
    HDC dc = ::GetDC(m_hWnd);
    if (dst != cl) {                                 // letterbox bars
        ::ExcludeClipRect(dc, dst.left, dst.top, dst.right, dst.bottom);
        ::FillRect(dc, &cl, (HBRUSH)::GetStockObject(BLACK_BRUSH));
        ::SelectClipRgn(dc, NULL);
    }
    ::SetStretchBltMode(dc, COLORONCOLOR);
    ::StretchBlt(dc, dst.left, dst.top, dst.Width(), dst.Height(), src, 0, 0, g_screenW, g_screenH, SRCCOPY);
    ::ReleaseDC(m_hWnd, dc);
    g_pBackBuffer->ReleaseDC(src);
}
