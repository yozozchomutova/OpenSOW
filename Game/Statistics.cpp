// Statistics.cpp - reconstruction of game state 22, the statistics screen shown
// after a campaign mission (entered from the win/lose screen, WinLose.cpp).
//
// Eight rows of bars, one pair (player 0 / player 1) per counter of
// g_playerStats (+ p*0x80 + row*4, rows 1..8): buildings / lost
// units / lost on the top line, sentries / lost, aircraft / lost on the bottom.
// The bars grow by m_time (scaled by how much there is to show); each row
// starts when the previous one is full and plays sound 0x2F when it completes.
// The first click / ESC shows everything at once, the second one leaves.
#include "Statistics.h"
#include "SowGlobals.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include "CoreInit.h"
#include "JpegLoader.h"
#include "Sprites.h"
#include "SpriteFont.h"
#include "Sound.h"
#include "Briefing.h"
#include "LevelMap.h"
#include "Renderer.h"

CStatistics g_Statistics;

static SowSurface* s_pPic = NULL;             // statistic.srf
static Gfx::Texture* s_picTex;
static SowFrame s_frames[50] = {};                     // bar pieces [0] / [1]
static BYTE*    s_frameData  = NULL;
static BYTE     s_prevKeys[256];                       // NOT original: edge detection

enum { SND_STAT_ROW = 0x2F, SND_STAT_TICK = 0x30 };    // sound slots

// ===========================================================================
//  Land 22 ends the campaign (state 2, the outro). Otherwise an available land
//  becomes done; if lands 1..20 are all done land 22 opens, else the first
//  still locked land of the fixed order below becomes available.
// ===========================================================================
static bool CompleteLand(int land)
{
    BYTE* st = g_PlayerCfg.m_land;
    if (land == 22) { SetGameState(2); return true; }
    if (land < 0 || land >= CPlayerConfig::MAX_LANDS || st[land] != LAND_AVAILABLE) return false;
    st[land] = LAND_DONE;
    int i = 1;
    while (i < 21 && st[i] == LAND_DONE) ++i;
    if (i >= 21) { st[22] = LAND_AVAILABLE; return false; }
    static const int kOrder[] = { 6, 4, 7, 3, 10, 11, 12, 13, 14, 15, 5, 16, 17, 18, 19, 8, 20, 21 };
    for (int l : kOrder)
        if (st[l] == LAND_LOCKED) { st[l] = LAND_AVAILABLE; return false; }
    return false;
}

void Statistics_StateHandler()
{
    if (g_49FBAC) {
        g_49FBAC = false;
        theApp.GetGameFrame()->UpdateRenderSize();   // (result ignored)
        if (!g_Statistics.Init()) {
            SetGameState(28);
            return;
        }
        memcpy(s_prevKeys, g_keys, sizeof s_prevKeys);
    }
    // input: done by CGameFrame::PollInput
    g_Statistics.Tick();
}

bool CStatistics::Init()
{
    g_Sound.PlayMusic("statistic.wav");
    if (!s_pPic) {
        int w, h;
        s_pPic = LoadSrfToSurface("data/pictures/statistic.srf", &w, &h);
        if (!s_pPic) return false;
    }
    if (!LoadTsp("sprites2/menu/statistic", s_frames, 50, &s_frameData))
        return false;
    m_time = 0;
    m_finished = false;
    m_step = false;
    m_stepAcc = 0;
    memset(m_played, 0, sizeof m_played);
    return true;
}

bool CStatistics::Tick()
{
    // profile +0x65 (ESC == 1, pressed this frame) or +0x0A (clicked)
    const bool esc = (g_keys[DIK_ESCAPE] & 0x80) && !(s_prevKeys[DIK_ESCAPE] & 0x80);
    memcpy(s_prevKeys, g_keys, sizeof s_prevKeys);
    if (esc || g_mouse.clicked) {
        if (!m_finished) {
            m_finished = true;
            m_time = 1000000;                          // show every bar at once
        } else {
            // network game -> state 28 (never here)
            const int land = g_curLand;
            if (land == 0x11) SetGameState(17);
            else if (land == 0x1D) {                   // mission complete
                SetGameState(25);
                g_PlayerCfg.Load();
                CompleteLand(g_lastLevel);
                g_PlayerCfg.Save();
            } else SetGameState(28);
        }
    }

    m_time += g_ticks;
    m_step = false;
    m_stepAcc += g_ticks;
    while (m_stepAcc >= 4) { m_stepAcc -= 4; m_step = true; }

    Draw();

    if (GetGameState() != 22) {
        if (s_pPic) s_pPic->Release();
        s_pPic = NULL;
        Gfx::FreeTexture(s_picTex);
        FreeTsp(s_frames, 50, &s_frameData);           // free
    }
    return true;
}

void CStatistics::RowSound(bool done, int row)
{
    if (done && !m_played[row]) {
        m_played[row] = true;
        g_Sound.Play(SND_STAT_ROW);
    }
}

void CStatistics::Draw()
{
    const int cx = g_screenW / 2, cy = g_screenH / 2;
    if (s_pPic && !Gfx::IsValid(s_picTex)) {
        Gfx::FreeTexture(s_picTex);
        s_picTex = Gfx::CreateTexture(s_pPic);
    }
    const RECT dst = { cx - 320, cy - 240, cx + 320, cy + 240 }, src = { 0, 0, 640, 480 };
    Gfx::Draw(s_picTex, dst, &src, Gfx::White, Gfx::BLEND_OPAQUE);

    // values of rows 1..8 for players 0 / 1
    int v[9][2];
    for (int r = 1; r <= 8; ++r)
        for (int p = 0; p < 2; ++p) v[r][p] = g_playerStats[p][r];
    int rowMax[9];
    for (int r = 1; r <= 8; ++r) rowMax[r] = max(v[r][0], v[r][1]);
    // every pair of rows shares a bar scale
    int pairMax[9];
    for (int r = 1; r <= 8; r += 2) pairMax[r] = pairMax[r + 1] = max(rowMax[r], rowMax[r + 1]);

    const int total = pairMax[1] + pairMax[3] + pairMax[5] + pairMax[7];
    // growth speed by how much there is to show
    m_budget = m_time * 2;
    if (total < 600) m_budget = m_time;
    if (total < 400) m_budget = m_time / 2;
    if (total < 200) m_budget = m_time / 3;

    // bar x offsets from the centre for the two players of rows 1..8 (in pairs
    // left / right), y: top line cy - 0x28, bottom line cy + 0xC7
    static const int kX[9][2] = { {0, 0},
        { -0xFA, -0xE1 }, { -0x5F, -0x46 }, { 0x4C, 0x65 }, { 0xDD, 0xF6 },
        { -0xFA, -0xE1 }, { -0x5F, -0x46 }, { 0x4C, 0x65 }, { 0xDD, 0xF6 } };

    bool done = false;
    for (int r = 1; r <= 8; ++r) {
        const int y = r <= 4 ? cy - 0x28 : cy + 0xC7;
        const int left = m_budget - rowMax[r];
        done = left >= 0 && left < 2;                  // the row has just become full
        DrawBar(cx + kX[r][0], y, 0, v[r][0], pairMax[r], done);
        DrawBar(cx + kX[r][1], y, 1, v[r][1], pairMax[r], done);
        m_budget += -2 - rowMax[r];                    // the next row grows after this one
        RowSound(done, r - 1);
    }
    if (done) m_finished = true;
}

// ===========================================================================
// CStatistics::DrawBar(x, y, kind, value, max, done)
//  A column of `kind` sprites, one per pixel up to 140 px at the row maximum,
//  drawn twice (brighter) when `done`, with the number above it.
// ===========================================================================
void CStatistics::DrawBar(int x, int y, int kind, int value, int maxValue, bool done)
{
    if (m_budget <= 0) return;
    int n = value;
    if (m_budget - value < 0) {                        // still growing
        n = m_budget;
        if (m_step) g_Sound.Play(SND_STAT_TICK);
    }
    std::string text;
    text = StrFormat("%d", n);

    if (n > maxValue) n = 0;
    const int h = maxValue == 0 ? 0 : n * 140 / maxValue;
    SowFrame f = s_frames[kind];
    for (int i = 0; i < h; ++i) {
        DrawSpriteAdd(x + g_scrollX, y + g_scrollY - i, false, f, Gfx::Screen, 0);
        if (done) DrawSpriteAdd(x + g_scrollX, y + g_scrollY - i, false, f, Gfx::Screen, 0);
    }
    const int w = SpriteTextWidth(text.c_str(), -2, FONT_MSG2);
    DrawSpriteText(x - w / 2 - 1, y - h - 20, text.c_str(), -2, Gfx::Screen, 0, FONT_MSG2, 0, 0, 0, 1);
}
