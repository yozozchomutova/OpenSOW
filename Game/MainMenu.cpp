// MainMenu.cpp – reconstruction of the main menu (state 28).
#include "MainMenu.h"
#include "SowGlobals.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include "CoreInit.h"
#include "JpegLoader.h"
#include "Sound.h"
#include "SpriteFont.h"
#include "Projectile.h"
#include "TextUi.h"
#include "LauncherDlg.h"
#include "Renderer.h"
#include "LevelEditor.h"
#include "NetGame.h"
#include <vector>

CMainMenu g_MainMenu;

// ---- menu globals ----
static SowSurface* g_pMainMenuPic = NULL;     // MainMenu.srf (640x480)
static Gfx::Texture* s_menuPicTex;                     // GPU copy of g_pMainMenuPic
static SowFrame g_menuCredits[50];                     // credits.tsp     (4 frames)
static SowFrame g_menuButtons[50];                     // 001_buttons.tsp (18 frames)
SowFrame g_menuLights[50];                             // 001_lights.tsp  (14 frames;
                                                       // projectile kind 0x20 and its trail, Projectile.cpp)
static BYTE*    g_menuButtonsData = NULL;
static BYTE*    g_menuCreditsData = NULL;
static BYTE*    g_menuLightsData  = NULL;
static int      g_lightsFrame = 0;                     // 0..19
static int      g_lightsDelay = 1;                     // ticks until next frame
// the flying lights: projectiles of kind 0x20 (count)
// their trail dots go to the effect list (g_effects)
static std::vector<CProjectile*> s_menuLights;

// The menu is laid out around the screen centre: every frame is drawn at (320, 240)
// and its hotspot places it (see the frame headers in Sprites.h).
static const int kMenuCX = 0x140, kMenuCY = 0xF0;

// NOT original: placeholder text buttons, a centred column
static const struct { int item; const char* label; } kItems[] = {
    { CMainMenu::NEW_GAME,  "NEW GAME" },
    { CMainMenu::LOAD_GAME, "LOAD GAME" },
    { CMainMenu::LEVEL_EDITOR, "LEVEL EDITOR" },
    { CMainMenu::NETWORK,   "MULTIPLAYER" },
    { CMainMenu::OPTIONS,   "OPTIONS" },
    { CMainMenu::QUIT,      "QUIT" },
};
static const int kNumItems = sizeof kItems / sizeof kItems[0];
static const int kBtnW = 1000, kBtnH = 150, kBtnStep = 152, kBtnFont = 108;
static RECT ItemRect(int i)
{
    const int top = g_screenH / 2 - kNumItems * kBtnStep / 2;
    return TextUi_Rect(g_screenW / 2 - kBtnW / 2, top + i * kBtnStep, kBtnW, kBtnH);
}

void MainMenu_StateHandler()
{
    if (g_49FBAC)                                      // first frame after SetGameState
    {
        g_49FBAC = false;
        NetGame_End();                                 // leaving a multiplayer game
        // clears the in-game object lists (units, buildings…) – nothing
        // exists yet in this reconstruction.
        if (!theApp.GetGameFrame()->UpdateRenderSize())
            return;
        if (!g_MainMenu.Init())
            return;
        SetFrameEvent();
        g_Sound.SetActive(true);                       // ends with +0x4D = 1
        g_Sound.PlayMusic("menu.wav");                 // on g_Sound
    }
    // and profile.UpdateCursor
    // done by CGameFrame::UpdateMouse in PollInput.
    g_MainMenu.Tick();
}

bool CMainMenu::Init()
{
    LoadConfig(&g_settings[g_curProfile]);
    // frees the saved-game list (CArray) – not used yet

    if (!g_pMainMenuPic) {
        int w, h;
        g_pMainMenuPic = LoadSrfToSurface("data/pictures/MainMenu.srf", &w, &h);
        if (!g_pMainMenuPic) {
            RequestQuit();
            return false;
        }
    }
    if (!LoadTsp("sprites2/menu/001_buttons", g_menuButtons, 50, &g_menuButtonsData)) return false;
    if (!LoadTsp("sprites2/menu/credits",     g_menuCredits, 50, &g_menuCreditsData)) return false;
    if (!LoadTsp("sprites2/menu/001_lights",  g_menuLights,  50, &g_menuLightsData))  return false;

    g_lightsFrame = 0;
    g_lightsDelay = 1;
    m_hover = m_prevHover = NONE;
    return true;
}

bool CMainMenu::Tick()
{
    // a 20-step counter, one step every 6 ticks (nothing reads it)
    for (int n = g_ticks; n > 0; --n)
        if (--g_lightsDelay <= 0) {
            g_lightsDelay = 6;
            if (++g_lightsFrame >= 20) g_lightsFrame = 0;
        }

    // ---- hover ----
    m_hover = NONE;
    const int mx = g_mouse.x, my = g_mouse.y;           // profile +0x38 / +0x3C
    for (int i = 0; i < kNumItems; ++i)                 // NOT original: text buttons
        if (TextUi_Hit(ItemRect(i), mx, my)) { m_hover = kItems[i].item; break; }

    if (m_prevHover != m_hover) {
        m_prevHover = m_hover;
        if (m_hover != NONE)
            g_Sound.Play(SFX_MAINMENU_MOVE);           // slot 0x1E
    }

    g_scrollX = g_scrollY = 0;

    // flying lights
    // While fewer than 3 exist: a projectile (0x26CC bytes) of
    // kind 0x20 from a random x just above (rand(2) == 0: y = -10) or just below
    // (y = screen height + 10) the screen to another such point (each end picked
    // on its own, so some only skim along one edge), Init (0x20, 0
    // sx, sy, tx, ty, 0), path, sound slot 0x1F (mainmenu-fly).
    if (s_menuLights.size() < 3) {
        auto edgePoint = [](int& x, int& y) {
            const bool below = (rand() % 2) != 0;
            x = rand() % g_screenW;
            y = below ? g_screenH + 10 : -10;
        };
        int sx, sy, tx, ty;
        edgePoint(sx, sy);
        edgePoint(tx, ty);
        CProjectile* p = new CProjectile;
        p->Init(0x20, 0, sx, sy, tx, ty, 0);
        p->BuildPath();
        s_menuLights.push_back(p);
        g_Sound.Play(SFX_MAINMENU_FLY);
    }
    // for each (from the last); at the end of its path,
    // delete and close the gap
    for (int i = (int)s_menuLights.size() - 1; i >= 0; --i)
        if (!s_menuLights[i]->Update()) {
            s_menuLights[i]->Impact();
            delete s_menuLights[i];
            s_menuLights.erase(s_menuLights.begin() + i);
        }
    // for every effect (the trail dots), false removes it
    UpdateEffects();

    Draw();

    // ---- click ----
    if (g_mouse.clicked)                               // profile +0x0A
    {
        if (m_hover != NONE)
            g_Sound.Play(SFX_MAINMENU_OK);             // slot 0x1D
        switch (m_hover)
        {
        case NEW_GAME:  SetGameState(25); break;       // (is an empty function)
        case LOAD_GAME: SetGameState(17); break;
        case LEVEL_EDITOR: SetGameState(STATE_LEVEL_EDITOR); break;
        case NETWORK:   SetGameState(21); break;
        case OPTIONS:   SetGameState(19); break;
        case QUIT:
            SetGameState(0);
            RequestQuit();                             // PostMessage(WM_CLOSE)
            break;
        case CREDITS:   SetGameState(8); break;
        }
    }

    if (GetGameState() != 28)
        Release();
    return true;
}

void CMainMenu::Release()
{
    if (g_pMainMenuPic) { g_pMainMenuPic->Release(); g_pMainMenuPic = NULL; }
    Gfx::FreeTexture(s_menuPicTex);
    FreeTsp(g_menuButtons, 50, &g_menuButtonsData);
    FreeTsp(g_menuCredits, 50, &g_menuCreditsData);
    FreeTsp(g_menuLights,  50, &g_menuLightsData);
    // NOT original: the trail dots point into 001_lights, which was just freed.
    // The original leaves them until clears the lists.
    for (CEffect* e : g_effects) delete e;
    g_effects.clear();
}

void CMainMenu::Draw()
{
    // background stretched to the screen and dimmed (NOT original)
    TextUi_Background(s_menuPicTex, g_pMainMenuPic, false, 0.5f);

    // the flying lights (001_lights[0] added) and their trail dots (added)
    for (CProjectile* p : s_menuLights) p->Draw(Gfx::Screen, 0);
    for (CEffect* e : g_effects) e->Draw(Gfx::Screen, 0);

    // "data stream": random characters in medium_i, colour (0, 0x40, 0) added,
    // the original y 0x1CB / 0x1D4 of 480 kept from the bottom, repeated across the width
    char line[81];
    for (int i = 0; i < 80; ++i) line[i] = (char)('0' + rand() % 30);
    line[80] = 0;
    for (int x = 0; x < g_screenW; x += 640) {
        DrawSpriteText(x,      g_screenH - 480 + 0x1CB, line, 2, Gfx::Screen, 0, FONT_MEDIUM_I, 0, 0x40, 0, 1);
        DrawSpriteText(x - 10, g_screenH - 480 + 0x1D4, line, 2, Gfx::Screen, 0, FONT_MEDIUM_I, 0, 0x40, 0, 1);
    }

    // NOT original: glowing text buttons, the hovered one opaque
    for (int i = 0; i < kNumItems; ++i)
        Gfx::GlowText(kItems[i].label, ItemRect(i), kBtnFont, RGB(0x11, 0x11, 0x11), RGB(0x22, 0xFF, 0x22),
                      6, 0.5f, kBtnFont / 8, m_hover == kItems[i].item ? 1.0f : 0.6f);
    // project version, bottom left (replaces "Verze 1.3", bottom right)
    TextUi_Label(TextUi_Rect(20, g_screenH - 34, 300, 20), "Version " SOW_PROJECT_VERSION, RGB(255, 255, 255), 16);
}
