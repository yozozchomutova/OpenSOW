// States.cpp – the game screens driven by CGameFrame::Tick.
// Screens that are not reconstructed yet show a placeholder.
#include "States.h"
#include "SowGlobals.h"
#include "Sound.h"
#include "MainMenu.h"
#include "Options.h"
#include "Briefing.h"
#include "LoadMission.h"
#include "LoadingScreen.h"
#include "Intro.h"
#include "InGameMenu.h"
#include "InGameUI.h"
#include "WinLose.h"
#include "Statistics.h"
#include "SaveLoad.h"
#include "JpegLoader.h"
#include "Sprites.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include "CoreInit.h"
#include "Renderer.h"
#include "LevelEditor.h"
#include "NetworkLobby.h"
#include "Net.h"
#include "TextUi.h"
#include <cwchar>

// State 8 is the original rolling credits screen.  The text and
// art are already present in the game data; only the presentation was missing.
static SowSurface* s_creditsBackground = NULL;
static Gfx::Texture* s_creditsTex;
static SowFrame s_creditsFrames[10] = {};
static BYTE* s_creditsFrameData = NULL;
static SowFont* s_creditsHeadingFont = NULL;
static SowFont* s_creditsNameFont = NULL;
static int s_creditsElapsed = 0;

struct CreditLine { const wchar_t* text; bool heading; };
static const CreditLine kCredits[] = {
    { L"Programování", true }, { L"Emil Popovic", false },
    { L"Grafika a animace", true }, { L"Stefan Pavelka", false },
    { L"Hudba a efekty", true }, { L"Martin Demsky", false },
    { L"Dabing", true }, { L"Studio Hrádek", false },
    { L"Překlad", true }, { L"Marcela Reslová", false },
    { L"Lukáš Macura", false }, { L"Hlasy", true },
    { L"Jan Šťastný", false }, { L"Ivana Milbachová", false },
    { L"Obzvláště děkujeme", true }, { L"Vlado Saffa", false },
    { L"Radoslav Marusa", false }, { L"Michal Pekarik", false },
    { L"Kathleen Gallen", false }, { L"Juraj Koci", false },
    { L"Pavol Kovacik", false }, { L"Marcel Ratvaj", false },
    { L"Martin Sabo Balog", false }, { L"Richard Max", false },
    { L"Ludo Velas", false }, { L"Vlado Hudak", false },
};

static void InitCredits()
{
    s_creditsElapsed = 0;
    int w = 0, h = 0;
    s_creditsBackground = LoadSrfToSurface("data/pictures/credits.srf", &w, &h);
    if (!s_creditsBackground) {
        SetGameState(28);
        return;
    }
    LoadTsp("sprites2/menu/creditsB", s_creditsFrames, 10, &s_creditsFrameData);
    s_creditsHeadingFont = Font_Create(-22, true, "Times New Roman CE");
    s_creditsNameFont = Font_Create(-18, false, "Times New Roman CE");
}

static void ReleaseCredits()
{
    if (s_creditsBackground) { s_creditsBackground->Release(); s_creditsBackground = NULL; }
    Gfx::FreeTexture(s_creditsTex);
    FreeTsp(s_creditsFrames, 10, &s_creditsFrameData);
    Font_Free(s_creditsHeadingFont);
    Font_Free(s_creditsNameFont);
}

static void CreditsStateHandler()
{
    if (g_49FBAC) {
        g_49FBAC = false;
        if (!theApp.GetGameFrame()->UpdateRenderSize()) return;
        InitCredits();
        SetFrameEvent();
    }

    if (g_keys[DIK_ESCAPE] & 0x80 || g_mouse.clicked) {
        SetGameState(28);
    } else {
        s_creditsElapsed += g_ticks;
        if (s_creditsElapsed > 0x14e6) SetGameState(28);
    }

    if (s_creditsBackground && !Gfx::IsValid(s_creditsTex)) {
        Gfx::FreeTexture(s_creditsTex);
        s_creditsTex = Gfx::CreateTexture(s_creditsBackground);
    }
    if (Gfx::IsValid(s_creditsTex))                    // 1:1 from the top-left corner
        Gfx::Draw(s_creditsTex, RECT{ 0, 0, Gfx::Width(s_creditsTex), Gfx::Height(s_creditsTex) },
                  nullptr, Gfx::White, Gfx::BLEND_OPAQUE);

    const int y = g_screenH / 2 + 255 - s_creditsElapsed / 2;
    DrawSprite(g_screenW / 2 - 150, y, false, s_creditsFrames[0], Gfx::Screen, 0);
    DrawSprite(g_screenW / 2 + 150, y, false, s_creditsFrames[1], Gfx::Screen, 0);

    const int baseY = 500 - s_creditsElapsed / 2;
    for (int i = 0; i < (int)(sizeof(kCredits) / sizeof(kCredits[0])); ++i) {
        const int lineY = baseY + i * 30 + (i >= 14 ? 30 : 0);
        if (lineY < -35 || lineY > g_screenH + 10) continue;
        SowFont* font = kCredits[i].heading ? s_creditsHeadingFont : s_creditsNameFont;
        const int x = (g_screenW - Gfx::TextSizeW(kCredits[i].text, font).cx) / 2;
        Gfx::TextAtW(x + 1, lineY + 1, kCredits[i].text, font, Gfx::Rgba(0, 0, 0));
        Gfx::TextAtW(x, lineY, kCredits[i].text, font, kCredits[i].heading ? Gfx::Rgba(255, 255, 0) : Gfx::White);
    }

    if (GetGameState() != 8) ReleaseCredits();
}

static const char* const kStateNames[32] = {
    "(none)", "LoadIntroLevel (mI.sgv)", "LoadOutroLevel (mO.sgv)", "LoadingScreen",
    "(no handler)", "(no handler)", "(no handler)", "InGame",
    "Credits", "WinLoseScreen", "WinLoseScreen", "LoadCampaignMission",
    "LoadGame (in game)", "SaveGame (in game)", "Options (in game)", "PauseScreen",
    "NetConnecting", "Menu_429E70", "Menu_429F10", "Options",
    "InGameMenu (ESC)", "Menu_42A0D0", "Statistics", "Intro (logos)",
    "Menu_42A230", "NewCampaign (briefing)", "Briefing (in game)", "Briefing (next mission)",
    "MainMenu (reconstructed)", "Screen_42A520", "NetworkResult", "LevelEditor",
};

static void DrawPlaceholder(int state, const char* extra)
{
    SowFont* font = g_hFontSans15Bold ? g_hFontSans15Bold : TextUi_Font(15);
    char line[256];
    Gfx::TextAt(20, 20, "OpenSOW", font, Gfx::Rgba(255, 200, 0));
    sprintf(line, "Game state %d: %s", state, kStateNames[(state >= 0 && state <= 31) ? state : 0]);
    Gfx::TextAt(20, 50, line, font, Gfx::Rgba(220, 220, 220));
    if (extra) Gfx::TextAt(20, 100, extra, font, Gfx::Rgba(220, 220, 220));
    sprintf(line, "Screen %dx%d", g_screenW, g_screenH);
    Gfx::TextAt(20, 420, line, g_hFontCourier14 ? g_hFontCourier14 : font, Gfx::Rgba(140, 140, 140));
}

static bool KeyPressed(BYTE dik) { return (g_keys[dik] & 0x80) != 0; }

void RunStateHandler(int state)
{
    Net::Poll();                                       // lobby + game traffic, every state
    InGame_StepBehindMenu(state);
    if (GetGameState() != state) return;               // won or lost meanwhile
    switch (state)
    {
    case 3:     // LoadingScreen: loads adapting.srf + all unit sprites, then menu
        LoadingScreen_StateHandler();
        break;

    case 7:     // in game - buildings + scrolling so far, see LoadMission.cpp / Building.cpp
        InGame_StateHandler();
        break;

    case 8:     // Credits
        CreditsStateHandler();
        break;

    case 20:    // in-game ESC menu - see InGameMenu.cpp
        InGameMenu_StateHandler();
        break;

    case 21:    // multiplayer connect + lobby - see NetworkLobby.cpp
        NetworkLobby_StateHandler();
        break;

    case 11:    // mission intro video mNN.sgv + level load - see LoadMission.cpp
        LoadMission_StateHandler();
        break;

    case 17:    // load screen from the main menu - see SaveLoad.cpp
        SaveLoad_StateHandler(true);
        break;

    case 9:     // mission failed - see WinLose.cpp
    case 10:    // mission complete
        WinLose_StateHandler();
        break;

    case 22:    // statistics after a campaign mission - see Statistics.cpp
        Statistics_StateHandler();
        break;

    case 23:    // intro logo slideshow - see Intro.cpp
        Intro_StateHandler();
        break;

    case 28:    // MainMenu – reconstructed, see MainMenu.cpp
        MainMenu_StateHandler();
        break;

    case 14:    // in-game options (returns to state 7)
    case 19:    // Options from the main menu – see Options.cpp
        Options_StateHandler();
        break;

    case STATE_LEVEL_EDITOR:   // level editor - see LevelEditor.cpp
        LevelEditor_StateHandler();
        break;

    case 25:    // new campaign: intro video, world map, briefing – see Briefing.cpp
        Briefing_StateHandler(CBriefing::MODE_NEW);
        break;
    case 12:    // load screen from the ESC menu - see SaveLoad.cpp
        SaveLoad_StateHandler(true);
        break;
    case 13:    // save screen from the ESC menu - see SaveLoad.cpp
        SaveLoad_StateHandler(false);
        break;

    case 26:    // briefing opened in game with F2, returns to state 7
        Briefing_StateHandler(CBriefing::MODE_INGAME);
        break;
    case 27:    // briefing of g_curLand before the next mission
        Briefing_StateHandler(CBriefing::MODE_NEXT);
        break;

    default:
        DrawPlaceholder(state, "Press ESC to return to the main menu.");
        if (KeyPressed(DIK_ESCAPE)) SetGameState(28);
        break;
    }
}

void OnStateChar(UINT ch)
{
    if (GetGameState() == 7) InGameChar(ch);           // (chat line, cheats)
    if (GetGameState() == 21) NetworkLobby_Char(ch);   // address fields / lobby chat
    if (GetGameState() == STATE_LEVEL_EDITOR) LevelEditor_Char(ch);   // number fields
    SaveLoadChar(ch);                                  // while the save screen collects typing
}
