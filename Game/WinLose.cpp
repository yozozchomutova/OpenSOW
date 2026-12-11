// WinLose.cpp - reconstruction of game states 9 / 10, the end-of-mission screen.
// state handler (states 9 and 10 share it)
//
// Entered from the win/lose check (MissionLogic.cpp)
//   state 9  = mission failed   -> WinLoose frame 1, speech 01-mis-failed.wav
//   state 10 = mission complete -> WinLoose frame 0, speech 01-mis-complet.wav
// The last in-game frame is captured on entry and drawn red-tinted with every
// second row black, the banner over it. After 120
// ticks (2 s) a click or any key press leaves:
//   g_curLand = 0x1C (failed) / 0x1D (complete),
//   state 28 main menu when g_lastLevel == 0, else 22 statistics.
#include "WinLose.h"
#include "SowGlobals.h"
#include "CoreInit.h"
#include "Sprites.h"
#include "Sound.h"
#include "Briefing.h"
#include "LevelMap.h"
#include "Renderer.h"

static SowFrame s_frames[10] = {};                     // [0] win, [1] lose
static BYTE*    s_frameData  = NULL;
static int      s_timer      = 0;                      // CGameFrame +0x64
static BYTE     s_prevKeys[256];                       // NOT original: edge detection
static Gfx::Texture* s_frozen;                         // the last game frame

// Frozen frame: rows 0, 2, 4 .. red with a dim rest of green / blue, rows 1, 3, 5 .. black
static void Draw(bool failed)
{
    const RECT full = { 0, 0, g_screenW, g_screenH };
    const Gfx::Color black = Gfx::Rgba(0, 0, 0);
    if (Gfx::IsValid(s_frozen)) Gfx::Draw(s_frozen, full, nullptr, Gfx::Color{ 1, .25f, .25f, 1 }, Gfx::BLEND_OPAQUE);
    else Gfx::Fill(full, black, Gfx::BLEND_OPAQUE);
    Gfx::Scanlines(1, black, Gfx::BLEND_OPAQUE);
    // the banner at the screen centre (its own hotspot)
    DrawSprite(g_screenW / 2 + g_scrollX, g_screenH / 2 + g_scrollY, false, s_frames[failed ? 1 : 0], Gfx::Screen, 0);
}

static void FreeBanner()
{
    FreeTsp(s_frames, 10, &s_frameData);               // free
    Gfx::FreeTexture(s_frozen);
}

// ===========================================================================
// states 9 / 10
// ===========================================================================
void WinLose_StateHandler()
{
    const bool failed = GetGameState() == 9;

    if (g_49FBAC) {
        g_49FBAC = false;
        ResetFrameEvent();
        if (!LoadTsp("sprites2/extras/WinLoose", s_frames, 10, &s_frameData)) {
            RequestQuit();
            return;
        }
        s_frozen = Gfx::CaptureScene();
        // on g_Sound: speech by full path
        g_Sound.PlayVoiceFile(failed ? "data/sounds/speech/01-mis-failed.wav"
                                  : "data/sounds/speech/01-mis-complet.wav");
        ResetGameTimer();
        g_ticks = 0;
        s_timer = 0;
        memcpy(s_prevKeys, g_keys, sizeof s_prevKeys);
    }

    s_timer += g_ticks;
    Draw(failed);
    // input: done by CGameFrame::PollInput

    bool anyKey = false;
    for (int k = 0; k < 250; ++k)                      // profile +0x64 .. 250 keys
        if ((g_keys[k] & 0x80) && !(s_prevKeys[k] & 0x80)) anyKey = true;
    memcpy(s_prevKeys, g_keys, sizeof s_prevKeys);

    if (s_timer >= 120 && (g_mouse.clicked || g_mouse.rclicked || anyKey)) {   // +0x0A / +0x1A
        SetFrameEvent();
        g_curLand = failed ? 0x1C : 0x1D;
        SetGameState(g_lastLevel == 0 ? 28 : 22);
    }

    // when the byte is 1 the screen instead frees the
    // banner, goes back to state 7 and autosaves into savegame_0<Random(4)>
    // The flag is never set in a normal game - not ported.

    if (GetGameState() != 9 && GetGameState() != 10)
        FreeBanner();                                  // empty
}
