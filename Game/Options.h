// Options.h – the Options screen ("MOŽNOSTI"), game states 19 (from the main
// menu) and 14 (from the game). State handler 0x00429FB0 drives the object
// g_Options at 0x007284F8.
#pragma once
#include "SowCommon.h"
#include "UiButton.h"

class COptions
{
public:
    // toggles (labels = options.tsp frames 41..51)
    enum Toggle {
        T_RADAR, T_SHAKES, T_CLOUDS,                   // GRAFIKA
        T_SFX, T_VOICE, T_MUSIC,                       // ZVUK
        T_VBLANK, T_HWCURSOR,                          // DOPLŇKY
        T_KEYSCROLL_LABEL, T_MOUSESCROLL_LABEL, T_RESOLUTION_LABEL,   // no action
        NUM_TOGGLES
    };
    // arrows (frames 13..26, pressed 27..40), pairs of (less, more)
    enum Arrow {
        A_CLOUDS_DN, A_CLOUDS_UP, A_SFX_DN, A_SFX_UP, A_VOICE_DN, A_VOICE_UP,
        A_MUSIC_DN, A_MUSIC_UP, A_KEYSCROLL_DN, A_KEYSCROLL_UP,
        A_MOUSESCROLL_DN, A_MOUSESCROLL_UP, A_RES_DN, A_RES_UP,
        NUM_ARROWS
    };

    bool Init();
    bool Tick();
    void Draw();
    void DrawNumber(int x, int y, int value, WORD* bits, int pitch);
    void Release();                                    // tail of Tick

    DWORD      m_vtbl;                                 // +0x000
    int        m_hover, m_prevHover;                   // +0x004 / +0x008 (set to -1, unused)
    CSowButton m_toggle[NUM_TOGGLES];                  // +0x00C
    CSowButton m_arrow[NUM_ARROWS];                    // +0x42C
    CSowButton m_ok;                                   // +0x96C  "O.K."   – save
    CSowButton m_cancel;                               // +0x9CC  "STORNO" – reload (also ESC)
};

extern COptions g_Options;

void Options_StateHandler();
