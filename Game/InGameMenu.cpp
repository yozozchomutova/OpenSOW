// InGameMenu.cpp – the in-game ESC menu (state 20), see InGameMenu.h
// Opened from the game by ESC (profile key +0x65,: SetGameState(20)).
#include "InGameMenu.h"
#include "Font.h"
#include "SowGlobals.h"
#include "LoadingScreen.h"
#include "LoadMission.h"
#include "LevelMap.h"
#include "Briefing.h"
#include "CoreInit.h"
#include "Sound.h"
#include "Building.h"
#include "Unit.h"
#include "Projectile.h"
#include "JpegLoader.h"
#include "SaveLoad.h"
#include "KeyBindings.h"
#include "Renderer.h"

CInGameMenu g_InGameMenu;

// sound slots
enum { SND_MENU = 0x23, SND_HOVER = 0x24, SND_ITEM = 0x25, SND_YES = 0x26, SND_NO = 0x27 };

// "menu\ingame" frames
enum { F_BACK = 0, F_ITEM = 1, F_NO = 7, F_NO_HOVER = 8, F_YES = 9, F_YES_HOVER = 10 };

// The frozen game frame under the pause / ESC menu, every other row black
static Gfx::Texture* s_frozen;
static void FreezeFrame()
{
    Gfx::FreeTexture(s_frozen);
    s_frozen = Gfx::CaptureScene();
}
static void DrawFrozenFrame()
{
    const RECT full = { 0, 0, g_screenW, g_screenH };
    const Gfx::Color black = Gfx::Rgba(0, 0, 0);
    if (Gfx::IsValid(s_frozen)) Gfx::Draw(s_frozen, full, nullptr, Gfx::White, Gfx::BLEND_OPAQUE);
    else Gfx::Fill(full, black, Gfx::BLEND_OPAQUE);
    Gfx::Scanlines(0, black, Gfx::BLEND_OPAQUE);
}

// ESC edge: the original reads the profile key table (+0x65 == 1 "pressed this frame")
static BYTE s_prevEsc;                                 // NOT original
static bool EscHit()
{
    bool hit = (g_keys[DIK_ESCAPE] & 0x80) && !(s_prevEsc & 0x80);
    s_prevEsc = g_keys[DIK_ESCAPE];
    return hit;
}

// ===========================================================================
// State 15, the pause (key P): frozen frame, "P A U Z A" in the middle; P resumes
// ===========================================================================
void Pause_StateHandler()
{
    static bool prevP = true;                          // NOT original: edge of the pause action
    static SowFont* s_font = Font_Create(0x1C, true, "Courier New CE", false);
    if (g_49FBAC) {
        g_49FBAC = false;
        FreezeFrame();
        prevP = Action_Down(ACT_PAUSE);
    }
    DrawFrozenFrame();
    const char* t = "P A U Z A";
    const SIZE sz = Gfx::TextSize(t, s_font);
    const int x = g_screenW / 2 - sz.cx / 2, y = g_screenH / 2 - sz.cy / 2;
    Gfx::TextAt(x + 2, y + 2, t, s_font, Gfx::Rgba(0, 0, 0));
    Gfx::TextAt(x, y, t, s_font, Gfx::White);

    const bool pauseDown = Action_Down(ACT_PAUSE);
    const bool hit = pauseDown && !prevP;
    prevP = pauseDown;
    if (hit) {
        g_Map.m_dirty = 1;
        SetGameState(7);
    }
    if (GetGameState() != 15) Gfx::FreeTexture(s_frozen);
}

// ===========================================================================
// state 20
// ===========================================================================
void InGameMenu_StateHandler()
{
    if (g_49FBAC) {                                    // first frame after SetGameState
        g_49FBAC = false;
        g_saveMenu.CaptureThumbnail();                 // the save screen's picture (SaveLoad.cpp)
        FreezeFrame();
        g_Map.m_dirty = 1;                             // (redraw the map on return)
        g_InGameMenu.Init();
        s_prevEsc = g_keys[DIK_ESCAPE];                // NOT original: the ESC that opened the menu
    }
    // CGameFrame::UpdateMouse + profile keys/cursor (done by GameFrame)
    g_InGameMenu.Tick();
    g_InGameMenu.Draw();
    if (GetGameState() != 20) Gfx::FreeTexture(s_frozen);
}

void CInGameMenu::Init()
{
    m_active = true;                                   // +0x04
    m_mode = MODE_NONE;                                // +0x08
    const int cx = g_screenW / 2, cy = g_screenH / 2;

    for (int i = 0; i < NUM_ITEMS; ++i) {              // frames
        CSowButton& b = m_item[i];
        b.Init(cx, cy);
        b.SetRectFromFrame(g_spr_menu_ingame[F_ITEM + i], 2);   // box 2 px smaller vertically
        b.m_outside = 1;
        b.m_pressTimer = 0;
        b.SetFrames(g_spr_menu_ingame[F_ITEM + i]);
        b.m_sndEnter = SND_HOVER;
        b.m_sndClick = SND_ITEM;
    }
    m_no.Init(cx, cy);
    m_no.SetRectFromFrame(g_spr_menu_ingame[F_NO]);
    m_no.m_outside = 1;  m_no.m_pressTimer = 0;
    m_no.SetFrames(g_spr_menu_ingame[F_NO], g_spr_menu_ingame[F_NO_HOVER]);
    m_no.m_sndEnter = SND_HOVER;  m_no.m_sndClick = SND_NO;

    m_yes.Init(cx, cy);
    m_yes.SetRectFromFrame(g_spr_menu_ingame[F_YES]);
    m_yes.m_outside = 1;  m_yes.m_pressTimer = 0;
    m_yes.SetFrames(g_spr_menu_ingame[F_YES], g_spr_menu_ingame[F_YES_HOVER]);
    m_yes.m_sndEnter = SND_HOVER;  m_yes.m_sndClick = SND_YES;

    g_Sound.Play(SND_MENU);
}

// Restart the mission (yes in MODE_ASK_RESTART)
static void RestartMission()
{
    if (g_lastLevel == 0) {                            // not a campaign land
        FreeProjectiles();
        FreeUnits();
        FreeBuildings();
        LoadMission(std::string(""), 0);               // (literal = "")
        LoadConfig(&g_settings[g_curProfile]);
        SetGameState(5);                               // -> g_prevSelection = 0, state 7
    } else {
        SetGameState(27);                              // briefing of the land, then the mission again
        g_curLand = g_lastLevel;
    }
}

int CInGameMenu::Tick()
{
    if (!m_active) return -1;
    const int mx = g_mouse.x, my = g_mouse.y;          // profile +0x38 / +0x3C
    const bool click = g_mouse.clicked;                // profile +0x0A

    if (EscHit()) {                                    // profile +0x65 (DIK_ESCAPE) == 1
        m_active = false;
        SetGameState(7);
    }

    m_yes.Update();
    m_no.Update();
    for (CSowButton& b : m_item) b.Update();

    if (m_mode == MODE_ASK_RESTART) {
        if (m_yes.HitTest(mx, my) && click) {
            m_yes.Press(5);
            RestartMission();
        }
        if (m_no.HitTest(mx, my) && click) {
            m_no.Press(5);
            m_mode = MODE_NONE;
        }
    } else if (m_mode == MODE_ASK_QUIT) {
        if (m_yes.HitTest(mx, my) && click) {
            m_yes.Press(5);
            SetGameState(28);                          // main menu
        }
        if (m_no.HitTest(mx, my) && click) {
            m_no.Press(5);
            m_mode = MODE_NONE;
        }
    } else {
        for (int i = 0; i < NUM_ITEMS; ++i) {
            // network game: no load / save
            if (g_prevSelection != -1 && (i == I_LOAD || i == I_SAVE)) continue;
            // multiplayer: no load / save / restart (never here)
            if (!(m_item[i].HitTest(mx, my) && click)) continue;
            m_item[i].Press(5);
            switch (i) {
            case I_CONTINUE: m_active = false;         SetGameState(7);  break;
            case I_LOAD:     m_mode = MODE_LOAD;       SetGameState(12); break;
            case I_SAVE:     m_mode = MODE_SAVE;       SetGameState(13); break;
            case I_OPTIONS:  m_mode = MODE_OPTIONS;    SetGameState(14); break;
            case I_RESTART:  m_mode = MODE_ASK_RESTART; break;
            case I_QUIT:     m_mode = MODE_ASK_QUIT;    break;
            }
        }
    }

    if (GetGameState() == 7) {                         // back to the game
        g_Sound.Play(SND_MENU);
        // &&: network un-pause, not reconstructed
    }
    return 0x74;
}

// ===========================================================================
// Draw (over the frozen game frame)
// ===========================================================================
void CInGameMenu::Draw()
{
    if (!m_active) return;
    DrawFrozenFrame();
    // the sprite blitter subtracts the scroll offset, so it is added here
    DrawSprite(g_screenW / 2 + g_scrollX, g_screenH / 2 + g_scrollY, false,
               g_spr_menu_ingame[F_BACK], Gfx::Screen, 0);
    if (m_mode == MODE_ASK_RESTART || m_mode == MODE_ASK_QUIT) {
        m_yes.Draw(Gfx::Screen, 0);
        m_no.Draw(Gfx::Screen, 0);
    }
    for (CSowButton& b : m_item)
        if (b.IsActive()) b.Draw(Gfx::Screen, 0);     // hovered or pressed only
}
