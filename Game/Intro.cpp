// Intro.cpp - reconstruction of game state 23, the logo slideshow.
//
// Timeline (m_time counts 1/60 s ticks, a picture advances at m_time >= 120):
//   CI.srf 2 s -> CS.srf 2 s -> presents.srf 2 s -> nazov.srf 3.3 s -> state 1.
// ESC or a mouse click skips the current picture once it has been up for 1 s.
#include "Intro.h"
#include "SowGlobals.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include "CoreInit.h"
#include "JpegLoader.h"
#include "Sound.h"
#include "Renderer.h"

CIntro g_Intro;

static SowSurface* g_pIntroPic = NULL;
static Gfx::Texture* s_picTex;

// Releases the current picture, plays uvod.wav and loads the next one.
static bool ShowPicture(const char* path)
{
    g_Sound.PlayVoice("uvod.wav");                     // on g_Sound
    if (g_pIntroPic) g_pIntroPic->Release();
    g_pIntroPic = NULL;
    Gfx::FreeTexture(s_picTex);
    int w, h;
    g_pIntroPic = LoadSrfToSurface(path, &w, &h);
    if (!g_pIntroPic) {
        RequestQuit();
        return false;
    }
    return true;
}

void Intro_StateHandler()
{
    if (g_49FBAC) {
        g_49FBAC = false;
        if (!g_Intro.Init()) return;
    }
    // profile.UpdateCursor
    // done by CGameFrame::UpdateMouse in PollInput.
    g_Intro.Tick();
}

bool CIntro::Init()
{
    // Logo slideshow (CI/CS/presents/nazov.srf) only swaps display pictures and
    // replays uvod.wav - nothing load-bearing happens between stages 0 and 8, so
    // skip the whole thing straight to its stage-8 destination.
    SetGameState(28);
    return false;
}

bool CIntro::Tick()
{
    m_time += g_ticks;
    // profile (+ g_curProfile*0x338): +0x65 ESC key, +0x0A click
    if (((g_keys[DIK_ESCAPE] & 0x80) || g_mouse.clicked) && m_time >= 60)
        m_time = 1000;

    if (m_time >= 120) {
        switch (m_stage) {
        case 0: m_stage = 1; m_time = 1000; break;
        case 1: m_stage = 2; m_time = 1000; break;
        case 2: m_stage = 3; m_time = 1000; break;
        case 3: m_stage = 4; m_time = 1000; break;
        case 4: m_stage = 5; m_time = 0;    break;     // CI.srf has been up for 2 s
        case 5:
            m_stage = 6; m_time = 0;
            if (!ShowPicture("data/pictures/CS.srf")) return false;
            break;
        case 6:
            m_stage = 7; m_time = 0;
            if (!ShowPicture("data/pictures/presents.srf")) return false;
            break;
        case 7:
            m_stage = 8; m_time = -80;                 // title stays 200 ticks
            if (!ShowPicture("data/pictures/nazov.srf")) return false;
            break;
        case 8:
            // original: SetGameState(1) - the intro level mI.sgv
            // which isn't reconstructed yet, so the main menu follows.
            SetGameState(28);
            break;
        }
    }

    Draw();

    if (GetGameState() != 23) {                        // leaving the intro
        if (g_pIntroPic) g_pIntroPic->Release();
        g_pIntroPic = NULL;
        Gfx::FreeTexture(s_picTex);
    }
    return true;
}

// ===========================================================================
// CIntro::Draw - the 640x480 picture centred on the screen
// ===========================================================================
void CIntro::Draw()
{
    if (g_pIntroPic && !Gfx::IsValid(s_picTex)) {
        Gfx::FreeTexture(s_picTex);
        s_picTex = Gfx::CreateTexture(g_pIntroPic);
    }
    const int cx = g_screenW / 2, cy = g_screenH / 2;
    const RECT dst = { cx - 320, cy - 240, cx + 320, cy + 240 }, src = { 0, 0, 640, 480 };
    Gfx::Draw(s_picTex, dst, &src, Gfx::White, Gfx::BLEND_OPAQUE);
}
