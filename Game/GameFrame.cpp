// GameFrame.cpp - the game window: init, tick, shutdown, display modes and input
#include "GameFrame.h"
#include "Timer.h"
#include "Input.h"
#include "Ini.h"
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

void SetOsCursorHidden(bool hide)
{
    if (hide == s_osCursorHidden) return;
    if (hide) SDL_HideCursor(); else SDL_ShowCursor();
    s_osCursorHidden = hide;
}

// ---------------------------------------------------------------------------
// Window
// ---------------------------------------------------------------------------

CGameFrame::CGameFrame()
{
    Display_Load();
    KeyBind_Load();
    // created hidden, ApplyDisplay sets size and mode
    m_window = SDL_CreateWindow("OpenSOW", 640, 480, SDL_WINDOW_HIDDEN);
    if (!m_window) { SowLog("SDL_CreateWindow failed: %s", SDL_GetError()); return; }
#ifdef _WIN32
    m_hWnd = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(m_window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
#endif
    SDL_StartTextInput(m_window);                   // typed characters (save names, chat)
    SetOsCursorHidden(true);
}

void CGameFrame::HandleEvent(const SDL_Event& e)
{
    Input_HandleEvent(e);
    switch (e.type) {
    case SDL_EVENT_WINDOW_FOCUS_GAINED: OnFocus(true); break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:   OnFocus(false); break;
    case SDL_EVENT_KEY_DOWN:
        if (const unsigned ch = Input_ControlChar(e.key.scancode)) OnStateChar(ch);
        break;
    case SDL_EVENT_TEXT_INPUT:
        for (char c : Input_TextToAnsi(e.text.text)) OnStateChar((BYTE)c);
        break;
    }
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
    if (!m_window) return FatalError(std::string("Cannot create the game window: ") + SDL_GetError());
    if (!InitCore()) return false;
#ifdef _WIN32
    if (FAILED(CoInitialize(NULL))) return FatalError("Cannot initialize COM library");
#endif

    ApplyDisplay();
    if (!UpdateRenderSize()) return false;
    Gfx::SetAdapter(IniGetString(SowIniPath(), "Display", "Gpu").c_str());   // chosen in the launcher
    Gfx::Init(m_hWnd);                               // GDI present when it fails
    ResetFrameEvent();

    if (!LoadSpriteFonts()) return false;
    CreateGdiFonts();

    SDL_RaiseWindow(m_window);
    g_Sound.Init();                                  // not fatal
    Input_Reset();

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

    Input_Reset();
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
#ifdef _WIN32
    CoUninitialize();
#endif
    if (m_window) {
        SDL_StopTextInput(m_window);
        SDL_DestroyWindow(m_window);
        m_window = NULL;
#ifdef _WIN32
        m_hWnd = NULL;
#endif
    }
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
    const std::string ini = SowIniPath();
    auto get = [&](const char* sec, const char* key, int def) { return IniGetInt(ini, sec, key, def); };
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
    const std::string ini = SowIniPath();
    auto put = [&](const char* sec, const char* key, int v) { IniSetInt(ini, sec, key, v); };
    put("Display", "Mode", g_displayMode);
    put("Display", "Width", g_resList[g_displayRes].w);
    put("Display", "Height", g_resList[g_displayRes].h);
    put("Game", "AdvancerIdleSec", g_advancerIdleSec);
    put("Game", "UILayout", g_uiLayout);
    put("Game", "PauseWhenMinimized", g_pauseWhenMinimized ? 1 : 0);
}

// Largest rectangle with the game's aspect ratio, centred in a cw x ch client area
static void GetPresentRect(int cw, int ch, RECT& rc)
{
    SetRect(&rc, 0, 0, cw, ch);
    if (g_screenW <= 0 || g_screenH <= 0 || cw <= 0 || ch <= 0) return;
    if (cw == g_screenW && ch == g_screenH) return;
    int w = cw, h = MulDiv(w, g_screenH, g_screenW);
    if (h > ch) { h = ch; w = MulDiv(h, g_screenW, g_screenH); }
    rc.left = (cw - w) / 2;
    rc.top  = (ch - h) / 2;
    rc.right = rc.left + w;
    rc.bottom = rc.top + h;
}

// Captioned window with a w x h client area, shrunk to fit the desktop
void CGameFrame::FitWindowToScreen(int w, int h)
{
    SDL_Rect work = { 0, 0, w, h };
    SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(m_window), &work);
    int top = 0, left = 0, bottom = 0, right = 0;
    if (!SDL_GetWindowBordersSize(m_window, &top, &left, &bottom, &right)) { top = 32; left = right = bottom = 8; }
    const int availW = work.w - left - right, availH = work.h - top - bottom;
    if (w > availW) { h = MulDiv(h, availW, w); w = availW; }
    if (h > availH) { w = MulDiv(w, availH, h); h = availH; }
    SDL_SetWindowSize(m_window, w, h);
    SDL_SetWindowPosition(m_window, work.x + left + (availW - w) / 2, work.y + top + (availH - h) / 2);
}

// Windowed: captioned window. Borderless: desktop-sized fullscreen window.
// Fullscreen: exclusive mode at the resolution (SDL gives the desktop back on focus loss).
void CGameFrame::ApplyDisplay()
{
    if (!m_window || m_applying) return;
    m_applying = true;
    const DisplayRes& r = g_resList[g_displayRes];
    g_opt.windowed   = true;                         // input always uses the OS cursor
    g_opt.borderless = g_displayMode != DM_WINDOWED;

    if (g_displayMode == DM_WINDOWED) {
        SDL_SetWindowFullscreen(m_window, false);
        SDL_SetWindowBordered(m_window, true);
        SDL_ShowWindow(m_window);
        SDL_SyncWindow(m_window);                    // borders are known once shown
        FitWindowToScreen(r.w, r.h);
    } else {
        SDL_DisplayMode mode;
        const SDL_DisplayMode* exclusive = NULL;     // NULL = borderless desktop
        if (g_displayMode == DM_FULLSCREEN) {
            if (SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(m_window), r.w, r.h, 0.0f, false, &mode))
                exclusive = &mode;
            else SowLog("No %dx%d display mode (%s) -> borderless", r.w, r.h, SDL_GetError());
        }
        SDL_SetWindowFullscreenMode(m_window, exclusive);
        SDL_SetWindowFullscreen(m_window, true);
        SDL_ShowWindow(m_window);
    }
    SDL_SyncWindow(m_window);
    SDL_SetWindowMouseGrab(m_window, g_displayMode == DM_FULLSCREEN);

    if (g_pBackBuffer) UpdateRenderSize();
    m_applying = false;
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

// OS cursor mapped into the (scaled, letterboxed) game image. Outside the window it
// is clamped to the edge (edge scrolling in windowed mode).
void CGameFrame::UpdateMouse()
{
    const int oldX = g_mouse.x, oldY = g_mouse.y;
    float mx = 0, my = 0;
    SDL_MouseButtonFlags buttons;
    if (SDL_GetMouseFocus() == m_window) {
        buttons = SDL_GetMouseState(&mx, &my);
    } else {
        buttons = SDL_GetGlobalMouseState(&mx, &my);
        int wx = 0, wy = 0;
        SDL_GetWindowPosition(m_window, &wx, &wy);
        mx -= (float)wx;
        my -= (float)wy;
    }
    int cw = 0, ch = 0;
    SDL_GetWindowSize(m_window, &cw, &ch);
    RECT dst;
    GetPresentRect(cw, ch, dst);
    int x = (int)mx, y = (int)my;
    if (dst.right > dst.left && dst.bottom > dst.top) {
        x = MulDiv(x - dst.left, g_screenW, dst.right - dst.left);
        y = MulDiv(y - dst.top,  g_screenH, dst.bottom - dst.top);
    }
    g_mouse.x = max(0, min(g_screenW - 1, x));
    g_mouse.y = max(0, min(g_screenH - 1, y));

    const bool focused = (SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS) != 0;
    bool down  = focused && (buttons & SDL_BUTTON_LMASK);
    bool rdown = focused && (buttons & SDL_BUTTON_RMASK);
    if (g_opt.mouseX >= 0) { g_mouse.x = g_opt.mouseX; g_mouse.y = g_opt.mouseY; down = false; }
    for (int i = 0; i < g_opt.numClicks; ++i)        // test hook: scripted clicks
        if (m_frames == g_opt.clicks[i].frame) {
            g_opt.mouseX = g_mouse.x = g_opt.clicks[i].x;
            g_opt.mouseY = g_mouse.y = g_opt.clicks[i].y;
            down = true;
        }

    g_mouse.dx = g_mouse.x - oldX;
    g_mouse.dy = g_mouse.y - oldY;
    g_mouse.wheel = Input_TakeWheel();
    g_mouse.clicked   = down && !g_mouse.down;
    g_mouse.released  = !down && g_mouse.down;
    g_mouse.down      = down;
    g_mouse.rclicked  = rdown && !g_mouse.rdown;
    g_mouse.rreleased = !rdown && g_mouse.rdown;
    g_mouse.rdown     = rdown;
    Input_Read(g_keys);
}

void CGameFrame::OnFocus(bool active)
{
    g_Sound.SetFocused(active || !g_pauseWhenMinimized);
    if (!active) {
        Input_Reset();                               // keys released in the background
        SDL_SetWindowMouseGrab(m_window, false);
        return;
    }
    SDL_SetWindowMouseGrab(m_window, g_displayMode == DM_FULLSCREEN);
    ResetTicks();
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

// BMP of the back buffer (-shot)
static void SaveScreenshot(const char* path)
{
    SurfaceDesc sd = {};
    if (!g_pBackBuffer || !g_pBackBuffer->Lock(&sd)) return;
    if (SDL_Surface* s = SDL_CreateSurfaceFrom(g_screenW, g_screenH, SDL_PIXELFORMAT_RGB565, sd.lpSurface, sd.lPitch)) {
        if (SDL_SaveBMP(s, SowNativePath(path).c_str())) SowLog("Screenshot saved: %s", path);
        SDL_DestroySurface(s);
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
    if (g_sprCursor[0] && IsAnyOf(state, { 7, 12, 13, 14, 17, 18, 19, 20, 21, 25, 26, 27, 28, 31 })) {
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
    if (!g_pBackBuffer || !m_window) return;
    int cw = 0, ch = 0;
    SDL_GetWindowSizeInPixels(m_window, &cw, &ch);
    RECT cl = { 0, 0, cw, ch }, dst;
    GetPresentRect(cw, ch, dst);
#ifdef _WIN32
    GdiFlush();                                      // GDI text in the DIB must land first
    if (Gfx::Ready()) {
        if (!Gfx::HasDraws()) Gfx::DrawSurface(g_pBackBuffer);
        if (Gfx::Present(cl, dst, g_screenW, g_screenH, Gfx::SyncIntervalFor60(m_hWnd))) return;
    }
    HDC src;
    if (!g_pBackBuffer->GetDC(&src)) return;
    HDC dc = ::GetDC(m_hWnd);
    if (!EqualRect(&dst, &cl)) {                               // letterbox bars
        ::ExcludeClipRect(dc, dst.left, dst.top, dst.right, dst.bottom);
        ::FillRect(dc, &cl, (HBRUSH)::GetStockObject(BLACK_BRUSH));
        ::SelectClipRgn(dc, NULL);
    }
    ::SetStretchBltMode(dc, COLORONCOLOR);
    ::StretchBlt(dc, dst.left, dst.top, (dst.right - dst.left), (dst.bottom - dst.top), src, 0, 0, g_screenW, g_screenH, SRCCOPY);
    ::ReleaseDC(m_hWnd, dc);
    g_pBackBuffer->ReleaseDC(src);
#endif
}
