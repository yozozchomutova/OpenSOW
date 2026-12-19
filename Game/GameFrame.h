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

    bool Init();
    bool Tick();
    void Shutdown();
    void HandleEvent(const SDL_Event& e);

    bool UpdateRenderSize();                          // (re)creates render surfaces for the display resolution
    void ApplyDisplay();                              // applies g_displayMode / g_displayRes to the window
    void Present();
    void EndMenuCanvas();                             // back to the real render size

private:
    void OnFocus(bool active);
    void FitWindowToScreen(int w, int h);
    void UpdateMouse();
    void DrawCursor();
    void BeginMenuCanvas(int state);

    bool m_shutDown = false;
    bool m_canvas = false;                            // menu drawn on the logical canvas
    int  m_realW = 0, m_realH = 0;                    // render size while the canvas is on
    bool m_applying = false;                          // ApplyDisplay re-entry guard
    int  m_frames = 0;                                // for -frames
};

// Display + game settings, playerSettings.cfg [Display] / [Game]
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
extern bool g_paused;                                 // P pause: input runs, simulation stops
void Display_Load();
void Display_Save();
const char* Display_ModeName(int mode);
