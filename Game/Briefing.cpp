// Briefing.cpp – reconstruction of the campaign screens (game states 25, 26, 27).
#include "Briefing.h"
#include "LevelMap.h"
#include "SowGlobals.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include "CoreInit.h"
#include "JpegLoader.h"
#include "Sprites.h"
#include "Sound.h"
#include "SpriteFont.h"
#include "SgvPlayer.h"
#include "TextUi.h"
#include "LevelEditor.h"
#include <clocale>

CBriefing     g_Briefing;
CPlayerConfig g_PlayerCfg;
int g_curLand = 0;
std::string g_customLevelPath;                          // picked by "Load .sowlvl"

// ---- screen resources ----
static SowSurface* g_pBriefingPic = NULL;     // briefing.srf (world map)
static Gfx::Texture* s_bgTex;                          // GPU copy of g_pBriefingPic
static SowFrame g_brief[50];                           // briefing.tsp: 40-frame land marker
static SowFrame g_landsBlue[30];                       // lands_blue.tsp   [land-1]
static SowFrame g_landsRed[30];                        // lands_red.tsp    [land-1]
static SowFrame g_landsPoints[30];                     // lands_points.tsp [land-1]
static SowFrame g_landsButtons[20];                    // lands_buttons.tsp
static BYTE* g_briefData       = NULL;
static BYTE* g_landsBlueData   = NULL;
static BYTE* g_landsRedData    = NULL;
static BYTE* g_landsPointsData = NULL;
static BYTE* g_landsButtonsData= NULL;
static bool  g_bLoopVideo      = true;                 // mB.sgv still playable

// NOT original: high-resolution layout. Only the background picture is stretched
// over the whole screen; everything else (lands, corner video, marker, texts, boxes,
// buttons) is drawn 1:1 in a 640x480 frame centred on the screen.
static const int LAYOUT_W = 640, LAYOUT_H = 480;
static int  s_hovered = -1;                            // land under the mouse (map screen)
static bool s_initRed = false;                         // see Init / DrawStaticLands
static int LayoutX() { return g_screenW / 2 - LAYOUT_W / 2; }   // origin of the centred frame
static int LayoutY() { return g_screenH / 2 - LAYOUT_H / 2; }
static void OpenCornerVideo() { g_Video.Open("data\\levels\\mB.sgv", LayoutX() + 0x20, LayoutY() + 1); }

// lands_buttons.tsp frames
enum { BTN_START = 0, BTN_BACK = 1, BTN_START_LIT = 2, BTN_BACK_LIT = 3 };

// sound slots (see SowSfx in Sound.h)
enum { SND_LOCATION = 0x29, SND_TYPE = 0x2A, SND_TYPE02 = 0x2B, SND_RECT01 = 0x2C,
       SND_RECT02 = 0x2D, SND_BLINK = 0x2E, SND_BACK_TO_GAME = 0x32 };

static const int NUM_LANDS = 22;

// The 22 land texts: title, coordinates, briefing, goal (0x00438690, jump table 0x00438CD0)
struct LandText { const char* title; const char* coords; const char* text; const char* goal; };
static const LandText kLandText[NUM_LANDS] = {
#include "BriefingTexts.inc"
};
static const char kNoData[] = "Data nejsou k dispozici";   // ("data not available")

// ---------------------------------------------------------------------------
//  Input helpers. The original reads the profile key table (+0x64), where 1 means
//  "pressed this frame" (0 up, 2 held, 3 released, filled by 0x004123F0).
//  The reconstruction only has raw DirectInput states, so edges are computed here.
// ---------------------------------------------------------------------------
static BYTE s_prevKeys[256];
static BYTE s_keyHit[256];
static void UpdateKeyEdges()                           // NOT original
{
    for (int i = 0; i < 256; ++i) {
        s_keyHit[i] = (g_keys[i] & 0x80) && !(s_prevKeys[i] & 0x80);
        s_prevKeys[i] = g_keys[i];
    }
}
static bool KeyHit(int dik) { return s_keyHit[dik] != 0; }

// the game clock (ticks); only used here for the blinking lands.
// NOT original as a separate counter: the real one is advanced by the game loop.
static int s_gameClock = 0;

static BYTE LandStatus(int land)
{
    return (land >= 0 && land < CPlayerConfig::MAX_LANDS) ? g_PlayerCfg.m_land[land] : 0;
}
static SowFrame LandFrame(SowFrame* set, int land)
{
    return (land >= 1 && land <= 30) ? set[land - 1] : NULL;
}

// The typing cursor: '|' of font_briefing_small, then '~' (additive) half a glyph back.
// Title / coordinates use mode 2 (half additive), the text lines mode 0 at y + 9.
static void DrawTypingCursor(int x, int y, int mode = 0)
{
    DrawSpriteText(x, y, "|", 1, Gfx::Screen, 0, FONT_BRIEF_S, 0, 0, 0, mode, true);
}

static const Gfx::Color kBlack = { 0, 0, 0, 1 };

static void TextShadowed(int x, int y, const char* s)  // 2 black copies + white
{
    Gfx::TextAt(x + 2, y + 2, s, g_hFontCourier16, kBlack);
    Gfx::TextAt(x + 1, y + 1, s, g_hFontCourier16, kBlack);
    Gfx::TextAt(x, y, s, g_hFontCourier16, Gfx::White);
}

// Land title (white) and coordinates (black copies at -1 / +1), centred
static void DrawTitle(const char* title, const char* coords, SIZE* szTitle, SIZE* szCoords)
{
    const int oy = LayoutY();
    *szTitle = Gfx::TextSize(title, g_hFontCourier16);
    Gfx::TextAt(g_screenW / 2 - szTitle->cx / 2, oy + 0x5A, title, g_hFontCourier16, Gfx::White);
    *szCoords = Gfx::TextSize(coords, g_hFontCourier16);
    const int x = g_screenW / 2 - szCoords->cx / 2;
    Gfx::TextAt(x - 1, oy + 0x6D, coords, g_hFontCourier16, kBlack);
    Gfx::TextAt(x + 1, oy + 0x6F, coords, g_hFontCourier16, kBlack);
    Gfx::TextAt(x, oy + 0x6E, coords, g_hFontCourier16, Gfx::White);
}

// ===========================================================================
// WordWrap(text, starts, ends, maxWidth)
//  Splits `text` into lines narrower than maxWidth pixels in g_hFontCourier16.
//  Quirk kept: after a wrap the new line's first character isn't measured.
// ===========================================================================
static void WordWrap(const std::string& text, int* starts, int* ends, int maxWidth)
{
    setlocale(LC_CTYPE, "czech");
    HDC dc = GetDC(NULL);
    HGDIOBJ old = SelectObject(dc, g_hFontCourier16);
    SetBkMode(dc, TRANSPARENT);

    std::string line, fit;                             // line being built / last part that fitted
    int state = 1, start = 0, k = 0;
    const int len = (int)text.size();
    for (int i = 0; i < len && k < 50; ++i) {
        const bool last = i >= len - 1;
        if (state == 1) {
            char ch = text[i];
            if (ch != ' ' && !last)
                line += ch;
            else {
                SIZE sz = {};
                GetTextExtentPoint32A(dc, line.c_str(), (int)line.size(), &sz);
                if (sz.cx < maxWidth) {
                    fit = line;
                    line += ' ';
                    if (last) { start += (int)fit.size(); ends[k] = start + 1; }
                } else {                               // too wide: break after `fit`
                    state = 0;
                    start += (int)fit.size();
                    i = start;
                    ends[k++] = start;
                }
            }
        } else if (state == 0) {                       // look for the next line's first char
            if (last)
                starts[k] = 0;
            else if (text[i] != ' ') {
                starts[k] = i;
                start = i + 1;
                line.clear(); fit.clear();
                state = 1;
            }
        }
    }
    SelectObject(dc, old);                             // NOT original (it leaves the font selected)
    ReleaseDC(NULL, dc);
    setlocale(LC_CTYPE, "C");
}

// ===========================================================================
// (mode 0, state 25) (mode 1, state 26) (mode 2, state 27)
// ===========================================================================
bool Briefing_StateHandler(int mode)
{
    if (g_49FBAC) {
        g_49FBAC = false;
        if (!theApp.GetGameFrame()->UpdateRenderSize()) {
            if (mode == CBriefing::MODE_NEW) SetGameState(28);
            return true;
        }
        if (!g_Briefing.Init(mode)) {
            SetGameState(28);
            return true;
        }
        if (mode != CBriefing::MODE_NEW) g_Map.m_dirty = 1;   // = g_Map +0xB4
    }
    // 0x0041FCE0(&0x007290D0) + profile.UpdateCursor (0x004123F0): CGameFrame::UpdateMouse
    UpdateKeyEdges();
    s_gameClock += g_ticks;
    return g_Briefing.Tick();
}

bool CBriefing::Init(int mode)
{
    m_land = -1;
    g_PlayerCfg.Load();

    switch (mode) {
    case MODE_NEW:
        m_inGame = false;
        ResetFrameEvent();
        g_Sound.PlayMusic(Random(2) ? "brief.wav" : "brief2.wav");
        g_Video.Open("data\\levels\\mA.sgv", 0, 0);    // full-screen intro
        m_phase = PH_INTRO;
        m_time = 0;
        memset(&m_sndLocation, 0, 10);                 // +0x375 .. +0x37E
        break;
    case MODE_INGAME:                                  // everything at once, no sounds
        m_inGame = true;
        m_phase = PH_OPEN_ANIM;
        m_time = 100000;
        memset(&m_sndLocation, 1, 10);
        break;
    case MODE_NEXT:
        m_inGame = false;
        g_Sound.PlayMusic(Random(2) ? "brief.wav" : "brief2.wav");
        OpenCornerVideo();
        SetFrameEvent();
        m_phase = PH_BRIEFING;
        m_time = 0;
        m_land = g_curLand;
        memset(&m_sndLocation, 0, 10);
        break;
    }
    m_timer = 0;

    int w, h;                                          // results not checked by the original
    if (!g_pBriefingPic)
        g_pBriefingPic = LoadSrfToSurface("data\\pictures\\briefing.srf", &w, &h);
    LoadTsp("sprites2\\menu\\briefing",      g_brief,        50, &g_briefData);
    LoadTsp("sprites2\\menu\\lands_blue",    g_landsBlue,    30, &g_landsBlueData);
    LoadTsp("sprites2\\menu\\lands_red",     g_landsRed,     30, &g_landsRedData);
    LoadTsp("sprites2\\menu\\lands_points",  g_landsPoints,  30, &g_landsPointsData);
    LoadTsp("sprites2\\menu\\lands_buttons", g_landsButtons, 20, &g_landsButtonsData);

    SetLand(g_curLand);

    // The original paints every land (red = locked, blue = open/done) and its point
    // into the map picture here. NOT original: the picture is stretched to the screen,
    // so the lands are drawn 1:1 every frame instead (DrawStaticLands).
    g_scrollX = g_scrollY = 0;
    s_initRed = (mode != 0);                           // register leftover in the original
    return true;
}

// The static land shapes and points, centred 1:1 (see Init)
static void DrawStaticLands()
{
    const int cx = g_screenW / 2, cy = g_screenH / 2;
    bool red = s_initRed;
    for (int land = 1; land <= NUM_LANDS; ++land) {
        BYTE st = LandStatus(land);
        if (st == LAND_LOCKED) red = true;
        else if (st == LAND_DONE || st == LAND_AVAILABLE) red = false;
        DrawSprite(cx, cy, false, LandFrame(red ? g_landsRed : g_landsBlue, land), Gfx::Screen, 0);
        DrawSprite(cx, cy, false, LandFrame(g_landsPoints, land), Gfx::Screen, 0);
    }
}

// ===========================================================================
// CBriefing::SetLand(land) – texts and layout of the briefing
// ===========================================================================
void CBriefing::SetLand(int land)
{
    if (LandStatus(land) == LAND_LOCKED) {
        m_title = kNoData;
        m_coords = m_text = m_goal = "";
    } else if (land >= 1 && land <= NUM_LANDS) {
        const LandText& t = kLandText[land - 1];
        m_title = t.title;  m_coords = t.coords;  m_text = t.text;  m_goal = t.goal;
    }

    // marker = top-left of the land's point sprite drawn at the map centre (+3, +2),
    // in 640x480 map-layer coordinates
    const SowFrameHeader* p = (const SowFrameHeader*)LandFrame(g_landsPoints, land);
    m_markerX = LAYOUT_W / 2 - (p ? p->hotX : 0) + 3;
    m_markerY = LAYOUT_H / 2 - (p ? p->hotY : 0) + 2;

    m_textRect.left = 0x5D;  m_textRect.top = 0x98;  m_textRect.right = 0x217;  m_textRect.bottom = 0x188;
    for (int i = 0; i < 50; ++i)
        m_textStart[i] = m_textEnd[i] = m_goalStart[i] = m_goalEnd[i] = 0;

    const int wrapW = m_textRect.right - m_textRect.left - 50;
    WordWrap(m_text, m_textStart, m_textEnd, wrapW);
    WordWrap(m_goal, m_goalStart, m_goalEnd, wrapW);

    int goalLines = 0;
    while (goalLines < 50 && m_goalEnd[goalLines] != 0) ++goalLines;
    const int goalH = (goalLines + 1) * 20;

    // the goal box sits at the bottom (y 467), the text box ends above it
    m_goalRect = m_textRect;
    // the original compares the land being played (0x00424DE0), not `land`
    m_textRect.bottom = (g_curLand == 3 ? 0x1C4 : 0x1B5) - goalH;
    m_goalCX = (m_goalRect.right + m_goalRect.left) / 2;
    m_goalRect.top = 0x1D3 - goalH;
    m_goalCY = (m_goalRect.top + 0x1D3) / 2;
    m_goalRect.bottom = 0x1D3;
}

bool CBriefing::Tick()
{
    const int cx = g_screenW / 2, cy = g_screenH / 2;
    RECT dst = { cx - 320, cy - 240, cx + 320, cy + 240 };
    RECT src = { 0, 0, 640, 480 };

    m_timer += g_ticks;

    if (KeyHit(DIK_F2) && m_inGame)                    // profile +0xA0 (key 0x3C)
        goto leave;

    // click (after one second) or ESC skips the intro video
    if (((g_mouse.clicked && m_timer > 60) || KeyHit(DIK_ESCAPE)) && m_phase == PH_INTRO)
        m_phase = PH_FLASH;

    switch (m_phase) {                                 // jump table 0x004390F8
    case PH_INTRO:
        if (!g_Video.Update())
            m_phase = PH_FLASH;
        g_Video.DrawGpu();
        return true;

    case PH_FLASH: {                                   // one white frame after the video
        Gfx::Fill(RECT{ 0, 0, g_screenW, g_screenH }, Gfx::White, Gfx::BLEND_OPAQUE);
        g_Video.Close();
    }   // fall through
    case PH_OPEN_ANIM:
        if (g_bLoopVideo)
            OpenCornerVideo();
        if (!m_inGame) {
            SetFrameEvent();
            m_phase = PH_MAP;
        } else
            m_phase = PH_BRIEFING;
        return true;

    case PH_MAP:
    case PH_BRIEFING:
    {
        // NOT original: the background picture stretched over the whole screen,
        // the lands (painted into it by the original Init) drawn 1:1 centred
        const int phase = m_phase;
        TextUi_Background(s_bgTex, g_pBriefingPic, false);   // Briefing2.jpg or briefing.srf
        DrawStaticLands();
        if (g_bLoopVideo && !g_Video.Update()) {  // loop the corner animation
            g_Video.Close();
            OpenCornerVideo();
            if (!g_Video.Update())
                g_bLoopVideo = false;
        }
        if (g_bLoopVideo) g_Video.DrawGpu();
        if (phase == PH_MAP) MapLayer(); else BriefingLayer();
        if (!(phase == PH_MAP ? MapScreen() : BriefingScreen()))
            goto leave;
    }
        m_time += g_ticks;
        return true;

    default:
        return true;
    }

leave:
    g_Video.Close();
    Release();
    if (GetGameState() == 28) {                        // "back" on the map
        g_Sound.StopMusic();
        return true;
    }
    if (!m_inGame) {
        SetGameState(11);                              // load the campaign mission
        g_curLand = m_land;
        g_Sound.StopMusic();
        ResetFrameEvent();
    } else {
        g_Sound.Play(SND_BACK_TO_GAME);
        SetGameState(7);                               // back to the game
    }
    return true;
}

void CBriefing::Release()
{
    if (g_pBriefingPic) { g_pBriefingPic->Release(); g_pBriefingPic = NULL; }
    Gfx::FreeTexture(s_bgTex);
    FreeTsp(g_brief,        50, &g_briefData);
    FreeTsp(g_landsBlue,    30, &g_landsBlueData);
    FreeTsp(g_landsRed,     30, &g_landsRedData);
    FreeTsp(g_landsPoints,  30, &g_landsPointsData);
    FreeTsp(g_landsButtons, 20, &g_landsButtonsData);
}

// ===========================================================================
// TypeSound(kind): a key click every 4 ticks while text is typed
// ===========================================================================
void CBriefing::TypeSound(int kind)
{
    if ((unsigned)m_typeTimer >= 4) m_typeTimer = 4;
    m_typeTimer += g_ticks;
    if ((unsigned)m_typeTimer >= 4) {
        m_typeTimer -= 4;
        g_Sound.Play(kind == 2 ? SND_TYPE02 : SND_TYPE);
    }
}

// ===========================================================================
// CBriefing::MapScreen – pick a land on the world map
// ===========================================================================
// NOT original as a separate function: the land part of 0x00439110 (hover / blink),
// drawn 1:1 centred before the UI.
void CBriefing::MapLayer()
{
    const int cx = g_screenW / 2, cy = g_screenH / 2;
    const int mx = g_mouse.x, my = g_mouse.y;
    s_hovered = -1;
    bool hoverDrawn = false;
    bool red = false;                                  // uninitialised in the original
    for (int land = 1; land <= NUM_LANDS; ++land) {
        const BYTE st = LandStatus(land);
        bool blink = false;
        if (st == LAND_LOCKED) red = true;
        else if (st == LAND_DONE) red = false;
        else if (st == LAND_AVAILABLE) { blink = (s_gameClock % 60) <= 30; red = false; }

        SowFrame f = LandFrame(red ? g_landsRed : g_landsBlue, land);
        if (SpritePixelHit(mx, my, cx, cy, f) && !hoverDrawn) {
            s_hovered = land;
            DrawSpriteAdd(cx, cy, false, f, Gfx::Screen, 0);
            hoverDrawn = true;
            if (g_mouse.clicked && (st == LAND_AVAILABLE || st == LAND_DONE)) {
                m_time = 0;
                m_phase = PH_BRIEFING;
            }
        } else if (blink)
            DrawSpriteAdd(cx, cy, false, f, Gfx::Screen, 0);
    }
}

bool CBriefing::MapScreen()
{
    const int cx = g_screenW / 2, cy = g_screenH / 2;
    const int oy = LayoutY();
    const int mx = g_mouse.x, my = g_mouse.y;          // profile +0x38 / +0x3C
    m_budget = m_time;
    SIZE szTitle = {}, szCoords = {};

    // "back" button -> main menu (also ESC)
    if (SpritePixelHit(mx, my, cx, cy, g_landsButtons[BTN_BACK])) {
        DrawSpriteAdd(cx + g_scrollX, cy + g_scrollY, false, g_landsButtons[BTN_BACK_LIT], Gfx::Screen, 0);
        if (g_mouse.clicked) goto back;
    } else
        DrawSpriteAdd(cx + g_scrollX, cy + g_scrollY, false, g_landsButtons[BTN_BACK], Gfx::Screen, 0);
    if (KeyHit(DIK_ESCAPE)) goto back;

    // "Load .sowlvl" below the map: pick a custom level
    {
        const int w = 160, h = 24;
        const int y = min(LayoutY() + LAYOUT_H + 8, g_screenH - h - 8);
        const RECT r = TextUi_Rect(g_screenW / 2 - w / 2, y, w, h);
        const bool hover = TextUi_Hit(r, mx, my);
        TextUi_Box(r, RGB(0, 0, 0), hover ? RGB(255, 255, 255) : RGB(90, 90, 90));
        TextUi_Label(r, "Load .sowlvl", RGB(255, 255, 255), 16, DT_CENTER);
        static const char kFilter[] = "OpenSOW level (*.sowlvl)\0*.sowlvl\0All files\0*.*\0";
        std::string path;
        if (hover && g_mouse.clicked && LevelEditor_PickFile(false, kFilter, "sowlvl", path)) {
            g_customLevelPath = path;
            m_land = 0;                                // land 0 + path: Tick starts the custom mission
            return false;
        }
    }

    if (m_land != s_hovered) {                         // new land under the mouse: restart typing
        m_land = s_hovered;
        SetLand(s_hovered);
        m_time = m_budget = 0;
    }

    if (m_land == -1) return true;

    // land name and coordinates, typed one character per tick
    DrawTitle(m_title.substr(0, max(m_budget, 0)).c_str(), m_coords.substr(0, max(m_budget, 0)).c_str(), &szTitle, &szCoords);
    if (m_budget < (int)m_title.size()) {
        TypeSound(2);
        DrawTypingCursor(g_screenW / 2 + szTitle.cx / 2, oy + 0x64, 2);
    }
    if (m_budget < (int)m_coords.size()) {
        TypeSound(2);
        DrawTypingCursor(g_screenW / 2 + szCoords.cx / 2, oy + 0x78, 2);
    }
    return true;

back:
    SetGameState(28);
    return false;
}

// ===========================================================================
//  Every frame the whole briefing is redrawn from m_time: each stage of the
//  animation consumes part of m_budget and the next stage gets what is left.
//    1. the land marker zooms in (briefing.tsp 0..39, 2 ticks per frame)
//    2. the text box opens from the marker (darkened, with green guide lines)
//    3. the briefing text is typed in, 2 ticks per character
//    4. the goal box opens (after 15 ticks), then the goal is typed in
// ===========================================================================
// NOT original as a separate function: the land point and the zooming marker of
// drawn 1:1 in the centred frame.
void CBriefing::BriefingLayer()
{
    DrawSprite(g_screenW / 2, g_screenH / 2, false, LandFrame(g_landsPoints, m_land), Gfx::Screen, 0);
    int frame = m_time / 2;
    if (frame >= 40) frame = 39;
    if (frame < 0) frame = 0;
    for (int k = 0; k < 2; ++k)                        // drawn twice (brighter)
        DrawSpriteAdd(LayoutX() + m_markerX, LayoutY() + m_markerY, false, g_brief[frame], Gfx::Screen, 0);
}

bool CBriefing::BriefingScreen()
{
    const int cx = g_screenW / 2, cy = g_screenH / 2;
    const int ox = LayoutX(), oy = LayoutY();
    const int mx = g_mouse.x, my = g_mouse.y;

    if (m_inGame && (KeyHit(DIK_F2) || KeyHit(DIK_ESCAPE) || g_mouse.clicked))
        return false;

    setlocale(LC_CTYPE, "czech");
    m_budget = m_time;

    const WORD cLine = 0x3E0, cSide = 0x200, cLow = 0x620, cLowSide = 0x400;   // guide lines, RGB565 greens

    if (!m_sndBlink) { g_Sound.Play(SND_BLINK); m_sndBlink = true; }

    SIZE szTitle, szCoords;
    DrawTitle(m_title.c_str(), m_coords.c_str(), &szTitle, &szCoords);
    if (!m_sndLocation) { g_Sound.Play(SND_LOCATION); m_sndLocation = true; }

    // ---- 1. marker zoom ----
    int frame = m_budget / 2;
    if (frame >= 40) frame = 39;
    m_budget -= frame * 2;                             // the marker is drawn by BriefingLayer

    // ---- buttons: back to the map / start the mission ----
    if (!m_inGame && m_budget > 2) {
        if (SpritePixelHit(mx, my, cx, cy, g_landsButtons[BTN_BACK])) {
            DrawSpriteAdd(cx + g_scrollX, cy + g_scrollY, false, g_landsButtons[BTN_BACK_LIT], Gfx::Screen, 0);
            if (g_mouse.clicked) m_phase = PH_MAP;
        } else
            DrawSpriteAdd(cx + g_scrollX, cy + g_scrollY, false, g_landsButtons[BTN_BACK], Gfx::Screen, 0);

        if (SpritePixelHit(mx, my, cx, cy, g_landsButtons[BTN_START])) {
            DrawSpriteAdd(cx + g_scrollX, cy + g_scrollY, false, g_landsButtons[BTN_START_LIT], Gfx::Screen, 0);
            if (g_mouse.clicked) {
                setlocale(LC_CTYPE, "C");
                return false;                          // -> Tick: state 11
            }
        } else
            DrawSpriteAdd(cx + g_scrollX, cy + g_scrollY, false, g_landsButtons[BTN_START], Gfx::Screen, 0);
    }

    // ---- 2. text box grows from the marker ----
    if (m_budget > 2) {
        m_budget -= 2;
        if (!m_sndRect1) { g_Sound.Play(SND_RECT01); m_sndRect1 = true; }
        const int t = m_budget;
        int x0 = m_markerX - t * 8, x1 = m_markerX + t * 8;
        int y0 = m_markerY - t * 4, y1 = m_markerY + t * 4;
        if (x0 < m_textRect.left)   x0 = m_textRect.left;
        if (x1 > m_textRect.right)  x1 = m_textRect.right;
        if (y0 < m_textRect.top)    y0 = m_textRect.top;
        if (y1 > m_textRect.bottom) y1 = m_textRect.bottom;
        int used = abs(m_markerX - x0) / 4 / 2;
        used = max(used, abs(m_markerX - x1) / 4 / 2);
        used = max(used, abs(m_markerY - y0) / 2 / 2);
        used = max(used, abs(m_markerY - y1) / 2 / 2);
        m_budget -= used;

        x0 += ox; x1 += ox; y0 += oy; y1 += oy;        // NOT original: centred frame

        DarkenRect(x0, y0, x1, y1, Gfx::Screen, 0);
        const int W = g_screenW, H = g_screenH;        // guide lines across the screen
        DrawLineAdd(x0 - 1, 0, x0 - 1, H, cSide, Gfx::Screen, 0);
        DrawLineAdd(x0,     0, x0,     H, cLine, Gfx::Screen, 0);
        DrawLineAdd(x0 + 1, 0, x0 + 1, H, cSide, Gfx::Screen, 0);
        DrawLineAdd(x1 - 1, 0, x1 - 1, H, cSide, Gfx::Screen, 0);
        DrawLineAdd(x1,     0, x1,     H, cLine, Gfx::Screen, 0);
        DrawLineAdd(x1 + 1, 0, x1 + 1, H, cSide, Gfx::Screen, 0);
        DrawLineAdd(0, y0 - 1, W, y0 - 1, cSide, Gfx::Screen, 0);
        DrawLineAdd(0, y0,     W, y0,     cLine, Gfx::Screen, 0);
        DrawLineAdd(0, y0 + 1, W, y0 + 1, cSide, Gfx::Screen, 0);
        DrawLineAdd(0, y1 - 1, W, y1 - 1, cSide, Gfx::Screen, 0);
        DrawLineAdd(0, y1,     W, y1,     cLine, Gfx::Screen, 0);
        DrawLineAdd(0, y1 + 1, W, y1 + 1, cSide, Gfx::Screen, 0);
    }

    // ---- 3. briefing text ----
    {
        int x = ox + m_textRect.left + 20, y = oy + m_textRect.top + 20;
        if (m_land == 1) y -= 15;
        for (int i = 0; i < 50 && m_textEnd[i] > 0; ++i, y += 16) {
            if (!DrawTypedLine(m_text, m_textStart[i], m_textEnd[i], x, y)) break;
        }
    }

    // ---- 4. goal box and goal text ----
    if (m_budget > 15) {
        m_budget -= 15;
        if (!m_sndRect2) { g_Sound.Play(SND_RECT02); m_sndRect2 = true; }
        const int t = m_budget;
        int y0 = m_goalCY - t * 2, y1 = m_goalCY + t * 2;
        if (y0 < m_goalRect.top)    y0 = m_goalRect.top;
        if (y1 > m_goalRect.bottom) y1 = m_goalRect.bottom;
        m_budget -= max(abs(m_goalCY - y0), abs(m_goalCY - y1));
        y0 += oy; y1 += oy;
        DarkenRect(ox + m_goalRect.left, y0, ox + m_goalRect.right, y1, Gfx::Screen, 0);
        const int W = g_screenW;
        DrawLineAdd(0, y0 - 1, W, y0 - 1, cSide,    Gfx::Screen, 0);
        DrawLineAdd(0, y0,     W, y0,     cLine,    Gfx::Screen, 0);
        DrawLineAdd(0, y0 + 1, W, y0 + 1, cSide,    Gfx::Screen, 0);
        DrawLineAdd(0, y1 - 1, W, y1 - 1, cLowSide, Gfx::Screen, 0);
        DrawLineAdd(0, y1,     W, y1,     cLow,     Gfx::Screen, 0);
        DrawLineAdd(0, y1 + 1, W, y1 + 1, cLowSide, Gfx::Screen, 0);

        int x = ox + m_goalRect.left + 20, y = oy + m_goalRect.top + 10;
        for (int i = 0; i < 50 && m_goalEnd[i] > 0; ++i, y += 16) {
            if (!DrawTypedLine(m_goal, m_goalStart[i], m_goalEnd[i], x, y)) break;
        }
    }

    setlocale(LC_CTYPE, "C");
    if (m_phase == PH_MAP)                             // "back" was clicked: replay the sounds next time
        memset(&m_sndLocation, 0, 10);
    return true;
}

// One wrapped line of the briefing/goal text, typed 2 ticks per character
// (inlined twice in 0x00439750). Returns false when the budget ran out.
bool CBriefing::DrawTypedLine(const std::string& text, int start, int end, int x, int y)
{
    if (start < 0 || start >= (int)text.size() || end <= start) return false;
    std::string line = text.substr(start, end - start);
    if (line.empty()) return false;
    std::string shown = line.substr(0, max(m_budget / 2, 0));
    m_budget -= (int)shown.size() * 2;
    if (shown.empty()) return false;

    const SIZE sz = Gfx::TextSize(shown.c_str(), g_hFontCourier16);
    TextShadowed(x, y, shown.c_str());
    if ((int)shown.size() != (int)line.size()) {
        DrawTypingCursor(x + sz.cx, y + 10);
        TypeSound(1);
        TypeSound(1);
    }
    return true;
}

// ===========================================================================
//  CPlayerConfig – savegame\player.cfg (317 bytes, written through a CArchive)
//    WORD  1, WORD 0x1D6C
//    79    random bytes
//    20    random bytes + 1 byte so that the 21 bytes sum to 0xAC (mod 256)
//    50 x  { code, random }  code = base + i * 0x86 (mod 256),
//                            base 0x17 = locked, 0x2D = done, 0x4C = available
//    113   random bytes
//  A wrong code or checksum resets the progress to the defaults.
// ===========================================================================
void CPlayerConfig::SetDefaults()
{
    memset(m_land, LAND_LOCKED, sizeof m_land);
    m_land[1] = m_land[2] = m_land[9] = LAND_AVAILABLE;   // Kanada, Maroko, Švédsko
}

bool CPlayerConfig::Serialize(BYTE* buf, bool storing)
{
    if (storing) {
        int n = 0;
        *(WORD*)(buf + n) = 1;      n += 2;
        *(WORD*)(buf + n) = 0x1D6C; n += 2;
        for (int i = 0; i < 79; ++i) buf[n++] = (BYTE)Random(256);
        BYTE sum = 0;
        for (int i = 0; i < 20; ++i) { BYTE b = (BYTE)Random(256); buf[n++] = b; sum += b; }
        buf[n++] = (sum != 0xAC) ? (BYTE)(0xAC - sum) : 0;
        for (int i = 0; i < MAX_LANDS; ++i) {
            BYTE code = 0x17;
            if (m_land[i] == LAND_DONE) code = 0x2D;
            else if (m_land[i] == LAND_AVAILABLE) code = 0x4C;
            buf[n++] = (BYTE)(code + i * 0x86);
            buf[n++] = (BYTE)Random(256);
        }
        for (int i = 0; i < 0x71; ++i) buf[n++] = (BYTE)Random(256);
        return true;
    }

    if (*(WORD*)(buf + 2) != 0x1D6C) return false;              // badSchema
    bool bad = false;
    int n = 4 + 79;
    BYTE sum = 0;
    for (int i = 0; i < 21; ++i) sum += buf[n++];
    if (sum != 0xAC) bad = true;
    for (int i = 0; i < MAX_LANDS; ++i, n += 2) {
        BYTE code = (BYTE)(buf[n] + i * 0x7A);         // 0x7A = -0x86
        if      (code == 0x17) m_land[i] = LAND_LOCKED;
        else if (code == 0x2D) m_land[i] = LAND_DONE;
        else if (code == 0x4C) m_land[i] = LAND_AVAILABLE;
        else bad = true;
    }
    if (bad) SetDefaults();
    return true;
}

void CPlayerConfig::Load()
{
    std::vector<BYTE> data;
    if (!ReadFileBytes(SowSaveGameDir() + "player.cfg", data)) {   // NOT original: OpenSOWData\SaveGame
        SetDefaults();                                 // no file: defaults, and create it
        Save();
        return;
    }
    if (data.size() >= FILE_SIZE && Serialize(data.data(), false)) return;
    // the original reports the archive error and falls through to the defaults
    FatalError("Cannot load player config.\nCause: bad file");   // 0x004A7720 + 0x0049FB24
    SetDefaults();
    Save();
}

void CPlayerConfig::Save()
{
    const std::string path = SowSaveGameDir() + "player.cfg";   // NOT original: OpenSOWData\SaveGame (created there)
    BYTE buf[FILE_SIZE];
    Serialize(buf, true);
    if (!WriteFileBytes(path, buf, sizeof buf))
        FatalError("UnableToOpenFile '" + path + "'");
}
