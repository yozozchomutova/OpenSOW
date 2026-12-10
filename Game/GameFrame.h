// GameFrame.h - the game window (SDL3): init, per-frame tick, display modes, input
#pragma once
#include "SowCommon.h"

// Hides / shows the OS cursor over the game window (the game draws its own sprite cursor)
void SetOsCursorHidden(bool hide);

class CGameFrame
{
public:
    CGameFrame();

    SDL_Window* m_window = NULL;
#ifdef _WIN32
    HWND m_hWnd = NULL;                               // native window for D3D11 / GDI
#endif

    bool Init();
    bool Tick();
    void Shutdown();
    void HandleEvent(const SDL_Event& e);

    bool UpdateRenderSize();                          // (re)creates render surfaces for the display resolution
    void ApplyDisplay();                              // applies g_displayMode / g_displayRes to the window
    void Present();

private:
    void OnFocus(bool active);
    void FitWindowToScreen(int w, int h);
    void UpdateMouse();
    void DrawCursor();

    bool m_shutDown = false;
    bool m_applying = false;                          // ApplyDisplay re-entry guard
    int  m_frames = 0;                                // for -frames
};

// Display + game settings, SOWApp.ini [Display] / [Game]
enum { DM_WINDOWED = 0, DM_BORDERLESS = 1, DM_FULLSCREEN = 2, DM_COUNT = 3 };
enum { UI_LAYOUT_ENGLISH = 0, UI_LAYOUT_CZECH = 1 };
enum { ADVANCER_IDLE_MIN = 10, ADVANCER_IDLE_OFF = 30 };
struct DisplayRes { int w, h; };
extern const DisplayRes g_resList[];
extern const int g_numRes;
extern int  g_displayMode;
extern int  g_displayRes;                             // index into g_resList
extern int  g_advancerIdleSec;                        // idle advancer report delay (30 = off)
extern int  g_uiLayout;                               // HUD credits/research position
extern bool g_pauseWhenMinimized;
void Display_Load();
void Display_Save();
const char* Display_ModeName(int mode);
