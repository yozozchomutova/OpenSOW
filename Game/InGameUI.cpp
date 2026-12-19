// InGameUI.cpp – the in-game interface over the level (state 7), see InGameUI.h
// Init LevelInit AddSpecial
// Update HitTest
// Draw DrawMinimap DrawSpecialCount
// DrawCredits DrawResearch DrawShortcuts (F1)
// economy step event (speech part)
#include "InGameUI.h"
#include "SowGlobals.h"
#include "GameFrame.h"
#include "LoadingScreen.h"
#include "LevelMap.h"
#include "Building.h"
#include "Unit.h"
#include "Script.h"
#include "Sound.h"
#include "PlayerInput.h"
#include "InfoBoxText.h"
#include "Briefing.h"
#include "SpriteFont.h"
#include "SaveLoad.h"
#include "KeyBindings.h"
#include "TextUi.h"
#include "Sprites.h"
#include "NetGame.h"
#include <vector>

int g_research[3];
int g_credits[3];
int g_power[3];                                        // rebuilt from finished type-107 plants
CPlayerPanel g_panel[3];
bool g_showShortcuts;
int  g_placeSentry = -1;                               // profile +0x16C
static int s_blink;                                    // minimap building blink, 0..600
static bool s_radarJammed;                             // "no signal" picture (RMB on the minimap)
void ToggleRadarPicture() { s_radarJammed = !s_radarJammed; }

extern int g_lastLevel;                                // (LevelMap.cpp)
extern int g_gameMode;                                 // (Script.cpp)

enum { SND_PANEL_HOVER = 0x32, SND_F1 = 0x20 };

// sentry 1..5 cost in credits (jump table, also keys 1..5)
static const int kSentryCost[5] = { 200, 400, 600, 800, 1000 };

// lands whose radar frame is radar[0] (else radar[1])
static bool RadarSetA(int land)
{
    switch (land) { case 1: case 2: case 6: case 9: case 11: case 12: case 14: case 16: case 20: return true; }
    return false;
}

// clipped blit in screen coordinates with
// (x, y) = the frame's TOP-LEFT corner - unlike it ignores the hotspot
// and the scroll offset. DrawSprite subtracts both, so they are added back here.
static void DrawScreen(int x, int y, SowFrame f, WORD* bits, int pitch)
{
    if (!f) return;
    const SowFrameHeader* h = (const SowFrameHeader*)f;
    DrawSprite(x + h->hotX + g_scrollX, y + h->hotY + g_scrollY, false, f, bits, pitch);
}

static void SetRect4(CSowButton& b, int l, int t, int r, int bt) { SetRect(&b.m_rc, l, t, r, bt); }

// ===========================================================================
//  The event bar (CEventBar, one per player): text banners
//  at the bottom-left of the screen.
//    +0x04 / +0x08  map position of the last event (jumped to
//                   while a banner is shown: Space / NumPad 0)
//    +0x0C          CArray of 0x1C-byte entries {+4 text, +8 x, +0C y,
//                   +10 timer, +14 pending scroll, +18 frame}
// Add(type, x, y, player): every banner already shown gets 20 px
//    more to scroll down; the new one starts left of the screen by the width of
//    its text - behind the previous one
//    if any (x + previous x - 50) - at y -42 (from the bottom), timer 480.
//    The local player hears the speech.
// Update (local player, from the mouse handler) per
//    entry and tick: x < 10 slides right 3 px a tick (up to 10); then the timer
//    runs down (gone at 0) and the pending scroll moves it down at 30 px/s
// (row 30); gone once it is below the screen edge.
// Draw: last to first, the text top-left at (x, H + y).
// ===========================================================================
struct EventDef { int frame; const char* text; const char* speech; };
static const EventDef kEvents[25] = {          // texts:.. (cp1250)
    { -1, NULL, NULL },
    {  0, "Budova dobyta",                                  "06-building-captured" },          // 1
    {  1, "Ve\x9E znicena",                                 "04-turret-destroyed" },           // 2
    {  2, "Budova ztracena",                                "06-building-lost" },              // 3
    {  4, "Budova pos\xEDlena",                             "06-building-upgraded" },          // 4
    {  5, "\x8E\xE1" "dn\xFD prostor pro jednotky",         "03-no-space-for-units" },         // 5
    {  6, "Nov\xFD leteck\xFD \xFA" "der pripraven",        NULL },                            // 6
    {  7, "Nov\xE1 ve\x9E k pou\x9Eit\xED",                 "04-new-turret-available" },       // 7
    { 24, "Nov\xE9 technologie pripraveny",                 "03-new-techlevel-available" },    // 8
    {  8, "PVT znicen",                                     "03-advancer-destroyed" },         // 9
    {  9, "PVT bez \xFAkolu",                               "03-advancer-disengaged" },        // 10
    { 10, "Prid\xE1no 5000 kreditu",                        "02-5000-credits-arrived" },       // 11
    { 11, "Prid\xE1no 5000 v\xFDzkumn\xFD" "ch bodu",       "02-5000-research-arrived" },      // 12
    { 12, "Posily dorazily",                                "01-renforcement" },               // 13
    { 13, "20 minut do nasazen\xED posil",                  "07-20minutes-to-reinforce" },     // 14
    { 14, "10 minut do nasazen\xED posil",                  "07-10minutes-to-reinforce" },     // 15
    { 15, "5 minut do nasazen\xED posil",                   "07-05minutes-to-reinforce" },     // 16
    { 16, "2 minuty do nasazen\xED posil",                  "07-02minutes-to-reinforce" },     // 17
    { 17, "Bombard\xE9r pripraven",                         "05-bomber-ready" },               // 18
    { 18, "V\xFDsadek pripraven",                           "05-carryall-ready" },             // 19
    { 19, "Meteority pripraveny",                           "05-asteroid-ready" },             // 20
    { 20, "St\xEDhacka pripravena",                         "05-fighter-ready" },              // 21
    { 21, "Trojan pripraven",                               "05-tripler-ready" },              // 22
    { 22, "Ve\x9E opravena",                                "04-turret-repaired" },            // 23
    { 23, "Budova opravena",                                "06-building-repaired" },          // 24
};

struct EventEntry { int x, y, timer, pending, frame; };
struct CEventBar
{
    int lastX = -1, lastY = -1;                       // +0x04 / +0x08
    std::vector<EventEntry> e;                        // +0x0C, newest first
};
static CEventBar s_eventBar[MAX_PLAYERS];

static SowFont* EventFont() { return TextUi_Font(17, false); }

static const char* EventText(int frame)
{
    for (const EventDef& d : kEvents)
        if (d.text && d.frame == frame) return d.text;
    return NULL;
}

int SpeedStep(int speed, int phase);                   // Aircraft.cpp: [speed * 60 + phase]

void AddGameEvent(int type, int x, int y, int player)
{
    if (g_prevSelection != -1) return;                 // network game: handled
    if (type < 1 || type > 24 || player < 0 || player >= MAX_PLAYERS) return;
    CEventBar& bar = s_eventBar[player];
    if (x != -1) bar.lastX = x;
    if (y != -1) bar.lastY = y;
    const EventDef& d = kEvents[type];
    SowLog("Event %d (player %d, %d,%d): %s", type, player, x, y, d.text);
    for (size_t i = 0; i < bar.e.size(); ++i) bar.e[i].pending += 20;
    EventEntry n;
    n.x = 10 - Font_TextSize(EventFont(), d.text).cx;
    if (!bar.e.empty()) n.x += bar.e[0].x - 0x32;
    n.y = -42;  n.timer = 480;  n.pending = 0;  n.frame = d.frame;
    // NOT original: only the local player's bar is updated / drawn, so the
    // other players' banners aren't kept (the original lets them pile up)
    if (player == g_curProfile) bar.e.insert(bar.e.begin(), n);
    if (player == g_curProfile && d.speech)
        g_Sound.PlaySpeech(std::string("data/sounds/speech/") + d.speech + ".wav");
}

bool LastEventPos(int player, int* x, int* y)
{
    if (player < 0 || player >= MAX_PLAYERS || s_eventBar[player].e.empty()) return false;
    *x = s_eventBar[player].lastX;  *y = s_eventBar[player].lastY;
    return true;
}

static bool EventEntryStep(EventEntry& e)              // false = remove
{
    for (int t = 0; t < g_ticks; ++t) {
        if (e.x < 10) {
            for (int k = 0; k < 3 && e.x < 10; ++k) ++e.x;
            continue;
        }
        if (--e.timer <= 0) return false;
        if (e.pending > 0) {
            const int d = SpeedStep(30, g_tickRing[t % TICK_RING]);
            e.y += d;
            e.pending -= d;
            if (e.y > 0) return false;
        }
    }
    return true;
}

static void UpdateEventBar(int player)
{
    std::vector<EventEntry>& v = s_eventBar[player].e;
    for (int i = (int)v.size() - 1; i >= 0; --i)
        if (!EventEntryStep(v[i])) v.erase(v.begin() + i);
}

static void DrawEventBar(int player)
{
    const std::vector<EventEntry>& v = s_eventBar[player].e;
    for (int i = (int)v.size() - 1; i >= 0; --i) {
        const char* text = EventText(v[i].frame);
        if (!text) continue;
        // yellow with a dark lower-right and a light upper-left edge
        const int x = v[i].x, y = v[i].y + g_screenH;
        Gfx::TextAt(x + 1, y + 1, text, EventFont(), Gfx::Rgba(0, 0, 0));
        Gfx::TextAt(x - 1, y - 1, text, EventFont(), Gfx::Rgb(RGB(200, 200, 200), 0.5f));
        Gfx::TextAt(x, y, text, EventFont(), Gfx::Rgba(255, 228, 0));
    }
}

// ===========================================================================
//  Chat (single player too; the network send is left out)
// CStringArray lines (first char '1' / '2' = sender)
//    their timers (720 ticks, every frame); new lines go in front.
// typing; the text is profile +0x164.
//    Enter (key +0x80 = DIK_RETURN) starts typing; WM_CHAR while
//    typing: ESC cancels, Backspace deletes, '\r' commits (single player:
//    cheats.. - a recognised cheat empties the line), characters
//    >= 0x20 are added while the Sans15 width stays below 0x18B. The key
//    handler then adds "1" / "2" + text and stops typing; while
//    typing it doesn't run (no shortcuts, no key scrolling).
//    Draw: up to 4 lines (one more per empty line) centred at
//    y = 74 - 15 * i on a darkened box, Sans15, black shadow (+1, +1),
//    player 1 lines RGB(150, 200, 255), else RGB(0, 255, 0); the line being
//    typed (+ '|' 36 of every 60 tick phases) at (0x14, H - 0x43), white.
// ===========================================================================
static std::vector<std::string> s_chatLines;
static std::vector<int>     s_chatTimers;
static bool    s_chatTyping;
static bool    s_chatCommit;                           // the '\r' seen
static std::string s_chatInput;                        // profile +0x164
static bool    s_chatJustStarted;                      // NOT original, see InGameChar
static bool    s_drawFps;                              // "draw fps" (not reconstructed)
enum { SND_CHEAT_AIR = 0x31 };

bool ChatTyping() { return s_chatTyping; }

static SowFont* Sans15() { return g_hFontSans15 ? g_hFontSans15 : TextUi_Font(15, false); }
static SowFont* Courier14() { return g_hFontCourier14 ? g_hFontCourier14 : TextUi_Font(14, false); }

static int Sans15Width(const std::string& s) { return Font_TextSize(Sans15(), s.c_str()).cx; }

extern int  g_70D70C, g_70D718, g_70D714;              // Script.cpp: timer on, minutes, seconds
extern BYTE g_70D710;                                  // time limit ran out

// "s <id>": unit at a world point if the cell is free
static bool CheatSpawn(int type, int player, int x, int y)
{
    if (!((type >= 1 && type <= 15) || (type >= 40 && type <= 46))) return false;
    const int cx = x >> 5, cy = y >> 5;
    if ((unsigned)cx >= (unsigned)g_mapW || (unsigned)cy >= (unsigned)g_mapH) return false;
    const int i = cx * MAP_MAX + cy;
    if (g_gridGround1[i] || g_gridGround2[i]) return false;
    return CreateUnitObject(cx, cy, player, type) != NULL;
}

// "b <id>": finished building at a world point if its footprint is free
static bool CheatBuild(int type, int player, int wx, int wy)
{
    CBuilding probe;
    const int cx = wx >> 5, cy = wy >> 5;
    if (!probe.Init(cx, cy, player, type)) return false;
    if (cx < 0 || cy < 0 || cx + probe.m_w >= g_mapW || cy + probe.m_h >= g_mapH) return false;
    for (int x = cx; x < cx + probe.m_w; ++x)
        for (int y = cy; y < cy + probe.m_h; ++y) {
            if (!probe.Covers(x, y)) continue;
            const DWORD o = g_gridGround1[x * MAP_MAX + y];
            if ((o >= 1 && o <= 3 * MAX_UNITS) || g_Map.m_ground[x][y] != 0 || g_Map.m_noBuild[x][y] != 0) return false;
            for (int p = 0; p < MAX_PLAYERS; ++p)
                for (int i = 0; i < g_buildingCount[p]; ++i) {
                    const CBuilding* b = g_buildings[p][i];
                    if (b && !b->m_destroyed && b->Covers(x, y)) return false;
                }
        }
    if (!CreateBuilding(cx, cy, player, type, true)) return false;
    g_Map.m_dirty = 1;
    return true;
}

// Cheats: "cmd <value>" (single-player chat, server console)
bool RunCheat(const std::string& text, int me, int x, int y)
{
    char cmd[16] = {};
    int v = 1;
    if (sscanf(text.c_str(), "%15s %d", cmd, &v) < 1 || v < 0) return false;
    const std::string c(cmd);
    if (c == "gm") { g_credits[me] += v; return true; }
    if (c == "gr") { g_research[me] += v; return true; }
    static const struct { const char* s; int id; } kAir[5] = {
        { "gf", 0x20 }, { "gb", 0x1E }, { "gms", 0x22 }, { "gc", 0x1F }, { "gt", 0x21 } };
    for (int i = 0; i < 5; ++i)
        if (c == kAir[i].s) {
            g_Sound.Play(SND_CHEAT_AIR);
            for (int n = 0; n < v && n < 1000; ++n) g_panel[me].AddSpecial(kAir[i].id);
            return true;
        }
    if (c == "gom") { if (g_70D70C && !g_70D710) g_70D718 += v; return true; }
    if (c == "s") return CheatSpawn(v, me, x, y);
    if (c == "b") return CheatBuild(v, me, x, y);
    if (c == "fps") { s_drawFps = true; return true; }
    return false;
}

void InGameChar(UINT ch)
{
    if (!s_chatTyping || s_chatCommit) return;
    if (ch == '\r' && s_chatJustStarted) return;     // NOT original: the Enter that opened the line
    if (ch == 0x1B) { s_chatTyping = false; s_chatInput.clear(); return; }
    if (ch == '\r') {
        if (g_prevSelection == -1 && !NetGame_Active()) {   // single player
            const int me = g_curProfile;
            if (me >= 0 && me < MAX_PLAYERS && s_chatInput[0] == '/' &&
                RunCheat(s_chatInput.substr(1), me, MouseWorldX(), MouseWorldY())) s_chatInput.clear();
        }
        s_chatCommit = true;
        return;
    }
    if (ch == 8) {
        if (!s_chatInput.empty()) s_chatInput = s_chatInput.substr(0, (int)s_chatInput.size() - 1);
        return;
    }
    if (ch >= 0x20 && ch < 0x100 && Sans15Width(s_chatInput) < 0x18B)
        s_chatInput += (char)ch;
}

static void UpdateChatTimers()
{
    for (int i = (int)s_chatTimers.size() - 1; i >= 0; --i) {
        s_chatTimers[i] -= g_ticks;
        if (s_chatTimers[i] < 0) {
            s_chatTimers.erase(s_chatTimers.begin() + i);
            s_chatLines.erase(s_chatLines.begin() + i);
        }
    }
}

// colour '1' blue, '2' green, '0' server message; shown 720 ticks
static void AddChatLine(char colour, const std::string& text)
{
    s_chatLines.insert(s_chatLines.begin(), std::string(1, colour) + text);
    s_chatTimers.insert(s_chatTimers.begin(), 720);
}

static void DrawChat()
{
    if (s_chatLines.empty() && !(s_chatTyping && !s_chatInput.empty())) return;
    // the darkened boxes first, then the text
    struct Line { std::string text; int x, y; COLORREF c; };
    std::vector<Line> out;
    ScreenLock sc;
    if (!sc.ok) return;
    int max = 4;
    for (int i = 0; i < (int)s_chatLines.size() && i < max; ++i) {
        const std::string& l = s_chatLines[i];
        if ((int)l.size() <= 1) { ++max; continue; }
        const int y = 74 - 15 * i;
        int cx = Sans15Width(l);
        DarkenRect(g_screenW / 2 - cx / 2, y, g_screenW / 2 + cx / 2, y + 15, sc.bits, sc.pitch);
        cx -= 6;
        Line t;
        t.text = l.substr(1);
        t.x = g_screenW / 2 - cx / 2;  t.y = y;
        t.c = l[0] == '1' ? RGB(0x96, 0xC8, 0xFF) : l[0] == '2' ? RGB(0, 0xFF, 0) : RGB(0xFF, 0xDC, 0x78);
        out.push_back(t);
    }
    std::string typing;
    int tcx = 0;
    if (s_chatTyping && !s_chatInput.empty()) {
        typing = s_chatInput;
        if (g_tickPhase % 60 <= 35) typing += "|";
        tcx = Sans15Width(s_chatInput + "|");
        DarkenRect(15, g_screenH - 0x48, tcx + 0x19, g_screenH - 0x32, sc.bits, sc.pitch);
    }
    SowSurface* s = ScreenSurface();
    for (size_t i = 0; i < out.size(); ++i) {
        Font_TextOut(s, out[i].x + 1, out[i].y + 2, out[i].text.c_str(), Sans15(), RGB(0, 0, 0));
        Font_TextOut(s, out[i].x, out[i].y + 1, out[i].text.c_str(), Sans15(), out[i].c);
    }
    if (!typing.empty())
        Font_TextOut(s, 0x14, g_screenH - 0x43, typing.c_str(), Sans15(), RGB(0xFF, 0xFF, 0xFF));
}

// ===========================================================================
// tooltip: the name of the panel element under the
//  cursor (profile +0x168), product icons (>= 1000) "upgrade for 500";
//  sentries get their price. Courier14, x = cursor + 30 - width on the left
//  half of the screen, cursor - 30 - width on the right half (the text ends
//  30 px right / left of the cursor); black at (+0, +0) and (+2, +2), white
//  at (+1, +1).
// ===========================================================================
static void DrawTooltip(int hover)
{
    if (!g_lastLevel && hover == HOVER_RADAR) hover = HOVER_NONE;
    if (hover == HOVER_NONE) return;
    std::string s;
    if (hover >= 1000) s = "zv\xFD\x9A" "en\xED technick\xE9 \xFArovn\xEC za 500";
    else if (hover >= 1 && hover <= 0x73) s = kInfoName[hover];
    static const char* const kPrice[5] = { "  (200C)", "  (400C)", "  (600C)", "  (800C)", "  (1000C)" };
    if (hover >= HOVER_SENTRY && hover < HOVER_SENTRY + 5) s += kPrice[hover - HOVER_SENTRY];
    const SIZE sz = Font_TextSize(Courier14(), s.c_str());
    const int dx = (g_mouse.x < g_screenW / 2 ? 0x1E : -0x1E) - sz.cx;
    const int x = g_mouse.x + dx, y = g_mouse.y;
    SowSurface* bb = ScreenSurface();
    Font_TextOut(bb, x, y, s.c_str(), Courier14(), RGB(0, 0, 0));
    Font_TextOut(bb, x + 2, y + 2, s.c_str(), Courier14(), RGB(0, 0, 0));
    Font_TextOut(bb, x + 1, y + 1, s.c_str(), Courier14(), RGB(0xFF, 0xFF, 0xFF));
}

// ===========================================================================
// the building part of the tick-ring loop
// (one call per tick of phase 0 = once per game second; the loop
//  itself is in LoadMission.cpp). Per such tick the original runs, in order:
// (only when && !)   (MissionLogic.cpp TimeLimitStep)
// mission checks on the local player     NOT reconstructed
// the 7 occupancy grids      (CLevelMap::BuildGrids)
//    then every building of lists 0..2 that is finished (+0x68 == 0)
//    and alive (+0x69 == 0), for its owner (+0x8C):
//      0x6A lab:  research += 2..6 for level (+0x144) 1..5 (jump
//                 table), cap 9999; crossing 500: event 8
//      0x69 mine: credits += 2..6, cap 99999
//                 crossing 200 / 400 / 600 / 800 / 1000 while the panel's sentry
//                 flag 0..4 is set (+ p*0xC68): event 7, once
//  Wind power (0x6B) is not part of it: see UpdatePower.
// ===========================================================================
void SetEconomy(int player, int credits, int research)
{
    const int oldCredits = g_credits[player], oldResearch = g_research[player];
    g_credits[player] = credits;
    g_research[player] = research;
    if (oldResearch < 500 && research >= 500) AddGameEvent(8, -1, -1, player);
    for (int k = 0; k < 5; ++k)
        if (oldCredits < kSentryCost[k] && credits >= kSentryCost[k] && g_panel[player].m_flags[k]) {
            AddGameEvent(7, -1, -1, player);
            break;
        }
}

void EconomyStep()
{
    if (g_remoteSim) return;                           // the server sends the totals
    {
        for (int p = 0; p < MAX_PLAYERS; ++p)
            for (int i = 0; i < g_buildingCount[p]; ++i) {
                CBuilding* b = GetBuilding(p, i);
                if (!b || b->m_building || b->m_destroyed) continue;
                const int pl = b->m_player;
                if (pl < 0 || pl >= MAX_PLAYERS) continue;
                const int add = (b->m_144 >= 1 && b->m_144 <= 5) ? b->m_144 + 1 : 0;
                if (b->m_type == 0x6A) SetEconomy(pl, g_credits[pl], min(g_research[pl] + add, 9999));
                if (b->m_type == 0x69) SetEconomy(pl, min(g_credits[pl] + add, 99999), g_research[pl]);
            }
    }
}

// ===========================================================================
// (per player, after its input / AI step, before the
//  buildings' Update): [p] = 0, then for every building of
//  the list: a type 0x6B wind plant adds its +0x144 to its owner's total.
// checks nothing else - plants under construction or destroyed count.
// ===========================================================================
void UpdatePower(int p)
{
    if ((unsigned)p >= MAX_PLAYERS) return;
    g_power[p] = 0;
    for (int i = 0; i < g_buildingCount[p]; ++i)
        if (CBuilding* b = GetBuilding(p, i))
            if (b->m_type == 0x6B && (unsigned)b->m_player < MAX_PLAYERS)
                g_power[b->m_player] += b->m_144;
}

// ===========================================================================
// Init(player)
// ===========================================================================
void CPlayerPanel::Init(int player)
{
    m_player = player;                                 // +0x0C
    memset(m_spCount, 0, sizeof m_spCount);            // +0x10 .. +0x37
    m_spTimer = 0;                                     // +0x40
    m_hover = HOVER_NONE;
    m_infoLine = -1;  m_infoLocked = false;
    m_selected = NULL;                                 // +0x83C
    m_shown = NULL;  m_shownSelected = false;  m_hoverLevel = false;

    // the unit icon +0x29C gets the big box, the level mark +0xBC the small one
    for (int i = 0; i < MAX_BTN; ++i) {
        CSowButton& pr = m_prod[i];
        pr = CSowButton();
        pr.Init(-500, -500);
        SetRect4(pr, -0x1B, -0x1E, 0x1C, 0x1B);
        pr.m_sndEnter = SND_PANEL_HOVER;
        CSowButton& lv = m_prodLevel[i];
        lv = CSowButton();
        lv.Init(-500, -500);
        SetRect4(lv, -0x10, -0x11, 0x0F, 0x15);
        lv.m_sndEnter = SND_PANEL_HOVER;
    }
    for (int i = 0; i < MAX_BTN; ++i) {
        m_special[i] = CSowButton();
        m_special[i].Init(-500, -500);
        SetRect4(m_special[i], -1, -1, 1, 1);
        m_special[i].m_sndEnter = SND_PANEL_HOVER;
        m_specialNum[i] = 0;
        m_specialId[i] = -1;
    }
    for (int i = 0; i < MAX_BTN; ++i) {
        m_sentry[i] = CSowButton();
        m_sentry[i].Init(500, 500);
        SetRect4(m_sentry[i], -1, -1, 1, 1);
        m_sentry[i].m_sndEnter = SND_PANEL_HOVER;
        m_sentryId[i] = -1;
    }
    m_chat = false;                                    // +0xA4
    m_nProd = m_nSpecial = m_nSentry = 0;
    memset(m_prodChoice, 0, sizeof m_prodChoice);

    // one button per allowed sentry, icons ikony[25..29], ikonyaura[1] while pressed
    for (int k = 0; k < 5; ++k) {
        if (!m_flags[k]) continue;
        CSowButton& b = m_sentry[m_nSentry];
        m_sentryId[m_nSentry] = HOVER_SENTRY + k;      // button +0x48
        b.SetFrames(g_spr_ikony[25 + k]);              // k*4
        b.m_fOverlay = g_spr_ikonyaura[1];
        ++m_nSentry;
    }
    // all five slots slide in from x = +0x31 to -11 - 57 * i (bottom-right corner)
    for (int i = 0, x = -11; x > -296; ++i, x -= 57) {
        CSowButton& b = m_sentry[i];
        b.Init(0x31, -0x15);
        b.m_tx = x;  b.m_ty = -0x15;  b.m_speed = 6;
        b.m_fromRight = b.m_fromBottom = true;
        SetRect4(b, -0x2C, -0x15, 0x0D, 0x15);
        b.m_outside = 1;  b.m_pressTimer = 0;
    }

    // info box frame, hidden above the top edge until a factory is selected
    m_info = CSowButton();
    m_info.Init(-0x41, -0x5B);
    SetRect4(m_info, -0x41, -0x62, 0x41, 0x46);
    m_info.m_fromRight = true;
    m_info.m_outside = 1;  m_info.m_pressTimer = 0;
    m_info.SetFrames(g_spr_infobox[0]);

    m_upgrade = CSowButton();
    m_upgrade.Init(0, -1000);
    SetRect4(m_upgrade, -0x19, -0x0B, 0x19, 0x0C);
    m_upgrade.m_outside = 1;  m_upgrade.m_pressTimer = 0;
    m_upgrade.SetFrames(g_spr_ikonyrpoints[1], g_spr_ikonyrpoints[3]);
}

// ===========================================================================
// LevelInit: the radar frame in the top-right corner, as big as
//  the map in cells plus a 6 px border
// ===========================================================================
void CPlayerPanel::LevelInit()
{
    const int mw = g_Map.m_w, mh = g_Map.m_h;
    m_radar = CSowButton();
    m_radar.Init(-11 - mw, -1);
    m_radar.m_fromRight = true;                        // +0x95C
    m_radar.m_outside = 1;                             // +0x940
    m_radar.m_drawMode = 1;                            // +0x93C additive
    SetRect4(m_radar, 0, 0, mw + 12, mh + 12);
    m_radar.SetFrames(g_spr_radar[RadarSetA(g_lastLevel) ? 0 : 1]);
}

// ===========================================================================
// AddSpecial(id): air strike granted (0x1E bomber, 0x22 meteors
//  0x1F carry-all, 0x21 tripler, 0x20 fighter). A new icon slides in on the
//  left edge (x -19 -> 31, rows 51 px apart from y = 60); an existing one only
//  gets its count raised.
// ===========================================================================
void CPlayerPanel::AddSpecial(int id, bool announce)
{
    int kind, icon, ev;
    switch (id) {
    case 0x1E: kind = SP_BOMBER;   icon = 0x23; ev = 18; break;
    case 0x22: kind = SP_METEOR;   icon = 0x27; ev = 20; break;
    case 0x1F: kind = SP_CARRYALL; icon = 0x24; ev = 19; break;
    case 0x21: kind = SP_TRIPLER;  icon = 0x26; ev = 22; break;
    case 0x20: kind = SP_FIGHTER;  icon = 0x25; ev = 21; break;
    default: return;
    }
    if (announce) AddGameEvent(ev, -1, -1, m_player);  // on + player * 0x20
    const int n = ++m_spCount[kind];
    for (int i = 0; i < m_nSpecial; ++i)
        if (m_special[i].m_fNormal == g_spr_ikony[icon]) { m_specialNum[i] = n; return; }
    if (m_nSpecial >= MAX_BTN) return;

    CSowButton& b = m_special[m_nSpecial];
    const int y = m_nSpecial * 51 + 0x3C;
    b.Init(-0x13, y);
    b.m_tx = 0x1F;  b.m_ty = y;  b.m_speed = 5;
    SetRect4(b, -0x1E, -0x1A, 0x1C, 0x17);
    m_specialId[m_nSpecial] = icon;                    // +0x48
    b.m_outside = 1;  b.m_drawMode = 0;
    m_specialNum[m_nSpecial] = n;                      // +0x44
    b.SetFrames(g_spr_ikony[icon]);
    b.m_fOverlay = g_spr_ikonyaura[2];
    ++m_nSpecial;
}

// ===========================================================================
//  The info box contents (panel +0x960, Decompiled/25_InGameUIInput.cpp):
// SetState(s)          0 closed, 1 sliding in, 2 open animation
//               3 "No Info Available", 4 stats (never set: dead code in the
//               original), 5 description, 6 sliding out; sounds 0x33 / 0x34
// Select(building)     picture of the selected building (slot
// cached by type)
// Hover(line, id, locked) on every HitTest: a changed line ->
//               line -1: SetContent(1), locked: SetContent(0), else SetContent(2,
//               id) + the product picture (slot, cached)
// SetContent(kind, type): kind 1 the selected building (+0x50)
//               2 a hovered product, 0 "No Info Available"; restarts the open
//               animation (state 2) when the box is open; text lines +0x60 NAME,
//               +0x64 TYPE, +0x68 SHELL / BLAST, +0x6C OFFENCE, +0x70 DEFENCE,
//               +0x74 SCOPE, +0x78 SPEED, +0x80 description
//               wrapped into lines narrower than 0x69 px
// Update per tick: typing (states 3 / 5, one character per
//               typeDelay + 1 ticks), the frame animation (state 2 plays
//               infobox[0x15..0x1A] once, then state 3 / 5), the picture frame
// Draw by state: 1 / 6 infobox[2]; 2 infobox[0x15 + frame]
//               3 infobox[2 + frame] +; 4 / 5 infobox[2 + frame]
//               picture (additive, y +)
//               then (state != 0) infobox[1] subtracted
//  Unit stats come from a temporary object
//    OFFENCE / 10 = value * shots * sum(sequence shots) * 60 / cycle
//    DEFENCE hit points, SCOPE "%d" / "%d-%d"
//    SPEED body speed or "n/a"; buildings: DEFENCE hp / 100.
//  The text is the sprite font (SpriteFont.cpp); the word wrap
//  measures with GDI like the original (GetTextExtentPoint32).
// ===========================================================================
enum { SND_INFO_OPEN = 0x33, SND_INFO_CLOSE = 0x34 };

struct CInfoPicture                                   // 0x28 frames
{
    SowFrame f[0x28] = {};
    BYTE*    data = NULL;
    int      n = 0;
    int      type = -1;
    int      dy = 0;                                  // for this picture
    void Load(int t)
    {
        if (t == type) return;
        type = t;
        if (data) FreeTsp(f, 0x28, &data);
        n = 0;  dy = 0;
        if (t > 0 && t <= 108 && kInfoPic[t].file) {
            LoadTsp(std::string("sprites2/infobox/") + kInfoPic[t].file, f, 0x28, &data, &n);
            dy = kInfoPic[t].dy;
        }
    }
};

struct CInfoBox                                       // panel +0x960
{
    int frame = 0, nframes = 1, timer = 0, delay = 800;          // +0x04 .. +0x10
    int picFrame = 0, picCount = 1, picTimer = 0, picDelay = 800; // +0x14 .. +0x20
    int state = 0;                                    // +0x24
    int loops = 0;                                    // +0x28
    int typed = 0, total = 0, typeTimer = 0, typeDelay = 3;      // +0x2C .. +0x38
    bool done = false;                                // +0x40
    int wait = 0, waitTimer = 0, waitDelay = 1;       // +0x44 / +0x48 / +0x4C
    const CBuilding* sel = NULL;                      // +0x50 selected building
    int line = -2;                                    // +0x54 hovered product line
    int kind = 0;                                     // +0x58
    int type = 0;                                     // the content's type (owner)
    std::string noInfo = "No Info Available";         // +0x5C
    std::string line_[7];                             // NAME TYPE OFFENCE SCOPE DEFENCE SPEED SHELL
    std::string text;                                 // +0x80 description
    std::vector<std::string> desc;                    // lines
    CInfoPicture bpic, ppic;
};
static CInfoBox s_box;

static std::string UnitStatScope(const CMobileUnit& u)
{
    std::string s;
    if (!u.m_hasGfx) return "n/a";
    if (u.m_rangeMin) s = StrFormat("%d-%d", u.m_rangeMin, u.m_rangeMax); else s = StrFormat("%d", u.m_rangeMax);
    return s;
}
static int UnitStatOffence(const CMobileUnit& u)
{
    if (!u.m_hasGfx) return 0;
    int sum = 0;
    for (int i = 1; i < u.m_seqCount && i < 8; ++i)
        if (u.m_seq[i].shot >= 0) sum += u.m_seq[i].flag;
    const int cycle = (u.m_seqCount - 1) * u.m_stepDelay + u.m_reloadBase;
    if (cycle <= 0) return 0;
    return u.m_projValue * u.m_shots * sum * 600 / cycle;
}

static void InfoWrap(const std::string& text)          // words into lines < 0x69 px
{
    s_box.desc.clear();
    SowFont* font = g_hFontArial12 ? g_hFontArial12 : TextUi_Font(12, false);
    std::string cur;
    int i = 0, n = (int)text.size();
    while (i < n) {
        int j = i;
        while (j < n && text[j] != ' ') ++j;
        std::string word = text.substr(i, j - i + (j < n ? 1 : 0));
        std::string test = cur + word;
        const SIZE sz = Font_TextSize(font, test.c_str());
        if (sz.cx >= 0x69 && !cur.empty()) { s_box.desc.push_back(cur); cur = word; }
        else cur = test;
        i = j + 1;
    }
    if (!cur.empty()) s_box.desc.push_back(cur);
}

static void InfoSetState(int s)
{
    CInfoBox& c = s_box;
    const int old = c.state;
    c.state = s;
    switch (s) {
    case 0:
        c.frame = 0;  c.nframes = 1;  c.timer = 0;  c.delay = 800;
        c.picFrame = 0;  c.picCount = 1;  c.picTimer = 0;  c.picDelay = 800;
        c.kind = 0;
        break;
    case 1:
        if (old != 1) g_Sound.Play(SND_INFO_OPEN);
        break;
    case 2:
        c.frame = 0;  c.nframes = 6;  c.timer = 0;  c.delay = 1;  c.loops = 1;
        break;
    case 3: case 4: case 5:
        c.nframes = 6;  c.frame = 0;  c.timer = 0;  c.delay = 8;
        c.typeTimer = 0;  c.typeDelay = s == 3 ? 3 : 2;  c.typed = 0;  c.done = false;
        if (s == 5) {
            c.total = (int)c.text.size();
            InfoWrap(c.text);                          // window +0x304 = 0
        }
        break;
    case 6:
        if (old != 6 && old != 0) g_Sound.Play(SND_INFO_CLOSE);
        break;
    }
}

static void InfoSetContent(int kind, int type)
{
    CInfoBox& c = s_box;
    c.kind = kind;
    if (c.state != 0 && c.state != 1 && c.state != 6) InfoSetState(2);
    for (int i = 0; i < 7; ++i) c.line_[i].clear();
    c.text.clear();
    if (kind == 0) { c.total = (int)c.noInfo.size() + 4; return; }
    const CBuilding* b = NULL;
    if (kind == 1 && c.sel) { b = c.sel; type = b->m_type; }        // +0x50 -> +0x94
    c.type = type;
    // the picture animation: 32 frames (16 for 0x6A, 0x6C, 0x10..0x15), every 6 ticks
    c.picFrame = 0x63;  c.picTimer = 0;  c.picDelay = 6;
    c.picCount = (type == 0x6A || type == 0x6C || (type >= 0x10 && type <= 0x15)) ? 0x10 : 0x20;
    if (type <= 0 || type > 108) { c.line_[0] = "No Info Available"; return; }
    c.text = kInfoDesc[type];

    std::string s;
    s = StrFormat("NAME: %s", type <= 0x73 ? kInfoName[type] : "");
    c.line_[0] = s;
    const bool blast = type == 0x1B || type == 0xD || type == 0xE || type == 0xF ||
                       type == 0x28 || type == 0x29 || type == 0x2B || type == 0x2D;
    s = StrFormat(blast ? "BLAST: %s" : "SHELL: %s", kInfoShell[type]);
    c.line_[6] = s;

    auto unitStats = [&](int objType, int defence) {
        CMobileUnit* u = new CMobileUnit;
        if (u->Init(2, 2, 0, objType)) {
            s = StrFormat("OFFENCE: %d", UnitStatOffence(*u) / 10);  c.line_[2] = s;
            s = StrFormat("DEFENCE: %d", defence >= 0 ? defence : u->m_maxHp);  c.line_[4] = s;
            c.line_[3] = "SCOPE: " + UnitStatScope(*u);
            if (u->m_hasBody) s = StrFormat("SPEED: %d", u->m_bodySpeed); else s = "SPEED: n/a";
            c.line_[5] = s;
        }
        delete u;
    };
    if ((type >= 1 && type <= 15) || type == 46) {
        c.line_[1] = "TYPE: Ground unit";  unitStats(type, -1);
    } else if (type >= 16 && type <= 24) {
        c.line_[1] = "TYPE: Production";   c.line_[6].clear();
    } else if (type >= 25 && type <= 29) {
        c.line_[1] = "TYPE: Sentry Building";
        unitStats(0x6D + type - 25, (b ? b->m_maxHp : BuildingTypeMaxHp(type)) / 10);
    } else if (type >= 30 && type <= 34) {
        c.line_[1] = "TYPE: Air Forces";
        static const char* const kOff[5] = { "OFFENCE: 6000", "OFFENCE: special", "OFFENCE: 1000",
                                              "OFFENCE: 20000", "OFFENCE: ultimate" };
        c.line_[2] = kOff[type - 30];
        if (type == 31) c.line_[6] = "cargo: reinforcements";
    } else if (type == 40) {
        c.line_[1] = "TYPE: Advancer";     unitStats(type, -1);
    } else if (type >= 41 && type <= 45) {
        c.line_[1] = "TYPE: Walker robot"; unitStats(type, -1);
    } else if (type >= 100 && type <= 108) {
        c.line_[1] = "TYPE: Building";
        c.line_[2] = "OFFENCE: n/a";
        s = StrFormat("DEFENCE: %d", (b ? b->m_maxHp : BuildingTypeMaxHp(type)) / 100);  c.line_[4] = s;
        c.line_[3] = "SCOPE: n/a";
        c.line_[5] = "SPEED: n/a";
        c.line_[6].clear();
    } else {
        c.line_[0] = "No Info Available";
        for (int i = 1; i < 7; ++i) c.line_[i].clear();
    }
}

static void InfoSelect(const CBuilding* b)
{
    CInfoBox& c = s_box;
    if (c.sel == b) return;
    c.sel = b;
    if (b) c.bpic.Load(b->m_type);
}

// (id >= 1000 -> id - 1000)
static void InfoHover(int line, int id, bool locked)
{
    CInfoBox& c = s_box;
    if (id >= 1000) id -= 1000;
    if (line == c.line) return;
    c.line = line;
    if (line == -1) { InfoSetContent(1, id); return; }
    if (locked) { InfoSetContent(0, id); return; }
    InfoSetContent(2, id);
    c.ppic.Load(id);
}

static void InfoTick()
{
    CInfoBox& c = s_box;
    if (c.state == 0) return;
    for (int t = 0; t < g_ticks; ++t) {
        const int st = c.state;
        if ((st == 3 || st == 5) && --c.typeTimer < 0) {
            c.typeTimer = c.typeDelay;
            if (c.typed < c.total) ++c.typed;
        }
        if (st == 4) {                                 // unreachable in the original
            bool waiting = c.done;
            if (--c.typeTimer < 0) {
                c.typeTimer = c.typeDelay;
                if (c.typed < c.total) ++c.typed;
                else if (!c.done) { c.done = true; c.wait = 0; c.waitTimer = 0; c.waitDelay = 1; waiting = true; }
            }
            if (waiting && --c.waitTimer < 0) {
                c.waitTimer = c.waitDelay;
                if (c.wait < 100 && ++c.wait == 100) InfoSetState(5);
            }
        }
        if (--c.timer < 0) {
            c.timer = c.delay;
            if (++c.frame >= c.nframes) {
                c.frame = 0;
                if (c.state == 2 && --c.loops < 0) InfoSetState(c.kind == 0 ? 3 : 5);
            }
        }
        if (--c.picTimer < 0) {
            c.picTimer = c.picDelay;
            if (++c.picFrame >= c.picCount) c.picFrame = 0;
        }
    }
}

// the typed part of a line (+ '|' while typing) in the
// sprite font: small_o black, spacing -3 at (x, y), then small_i (0, 255, 128),
// spacing 1 at (x + 2, y) - white after the ':'
static void InfoText(WORD* bits, int pitch, int x, int y, const std::string& s, int& budget)
{
    if (s.empty() || budget <= 0) return;
    int n = min(budget, (int)s.size());
    budget -= (int)s.size();
    if (budget < 0) budget = 0;
    std::string t = s.substr(0, n);
    if (n < (int)s.size()) t += "|";
    DrawOutlinedText(x, y, t.c_str(), bits, pitch, FONT_SMALL_I, 0, 0xFF, 0x80);
}

// "No Info Available" typed, '}' while typing: msg_o black spacing -3
// at (x - 0x32, y - 0x32), msg_i (0, 255, 128) additive spacing 1 two px right
static void InfoNoInfo(WORD* bits, int pitch, int x, int y)
{
    std::string t = s_box.noInfo.substr(0, max(s_box.typed, 0));
    if ((int)t.size() < (int)s_box.noInfo.size()) t += "}";
    DrawSpriteText(x - 0x32, y - 0x32, t.c_str(), -3, bits, pitch, FONT_MSG_O, 0, 0, 0, 0);
    DrawSpriteText(x - 0x30, y - 0x32, t.c_str(), 1, bits, pitch, FONT_MSG_I, 0, 0xFF, 0x80, 1);
}

// the stats page (state 4, unreachable)
static void InfoStats(WORD* bits, int pitch, int X, int Y)
{
    CInfoBox& c = s_box;
    const int x = X - 0x36;
    int budget = c.typed;
    InfoText(bits, pitch, x,     Y + 0x0D, c.line_[0], budget);   // NAME     +0x60
    InfoText(bits, pitch, x,     Y + 0x16, c.line_[1], budget);   // TYPE     +0x64
    InfoText(bits, pitch, x,     Y + 0x1F, c.line_[2], budget);   // OFFENCE  +0x6C
    InfoText(bits, pitch, X + 8, Y + 0x1F, c.line_[3], budget);   // SCOPE    +0x74
    InfoText(bits, pitch, x,     Y + 0x28, c.line_[4], budget);   // DEFENCE  +0x70
    InfoText(bits, pitch, X + 8, Y + 0x28, c.line_[5], budget);   // SPEED    +0x78
    InfoText(bits, pitch, x,     Y + 0x31, c.line_[6], budget);   // SHELL    +0x68
}

// the description, four lines (x - 0x36, y + 9 + 0x0B * i); the
// window +0x304 moves down a line once the typing passes the line's end
static void InfoDescription(WORD* bits, int pitch, int X, int Y)
{
    CInfoBox& c = s_box;
    int before = 0, line = 0;
    while (line + 1 < (int)c.desc.size() && before + (int)c.desc[line].size() < c.typed) {
        before += (int)c.desc[line].size(); ++line;
    }
    const int first = max(0, line - 3);
    int skip = 0;
    for (int i = 0; i < first; ++i) skip += (int)c.desc[i].size();
    int budget = c.typed - skip;
    for (int i = 0; i < 4 && first + i < (int)c.desc.size(); ++i)
        InfoText(bits, pitch, X - 0x36, Y + 9 + 0x0B * i, c.desc[first + i], budget);
}

// (X = W + m_info.x, Y = m_info.y; the back buffer is locked)
static void InfoDraw(const CPlayerPanel& pn, WORD* bits, int pitch)
{
    CInfoBox& c = s_box;
    if (c.state == 0) return;
    const int X = g_screenW + pn.m_info.m_x, Y = pn.m_info.m_y;
    const int sx = X + g_scrollX, sy = Y + g_scrollY;
    auto box = [&](int i) { if (i >= 0 && i < 100 && g_spr_infobox[i]) DrawSprite(sx, sy, false, g_spr_infobox[i], bits, pitch); };
    auto picture = [&]() {
        const CInfoPicture& p = c.kind == 1 ? c.bpic : c.ppic;
        if (c.picFrame < p.n && p.f[c.picFrame])
            DrawSpriteAdd(sx, sy + p.dy, false, p.f[c.picFrame], bits, pitch);
    };
    switch (c.state) {
    case 1: case 6: box(2); break;
    case 2: box(0x15 + c.frame); break;
    case 3: box(2 + c.frame); InfoNoInfo(bits, pitch, X, Y); break;
    case 4: box(2 + c.frame); picture(); InfoStats(bits, pitch, X, Y); break;   // when done
    case 5: box(2 + c.frame); picture(); InfoDescription(bits, pitch, X, Y); break;
    }
    if (g_spr_infobox[1]) DrawSpriteSubtract(sx, sy, g_spr_infobox[1], bits, pitch, true);
}

// ===========================================================================
// Update
// ===========================================================================
void CPlayerPanel::Update()
{
    UpdateSelection();
    UpdateButtons();
}

// ===========================================================================
// UpdateSelection
//  The first selected building of the player's own list (+0x88 + player,
//  not destroyed +0x69) opens the info box (state 1
//  SetContent(1, type), frame target y 99) - again only when the box was
//  closed (+0x984 0 / 6) or showed another building (+0x9B0). Nothing
//  selected: the box closes (state 6, target y -0x5B) and
//  the building under the cursor (profile cell +0x48 / +0x4C ->
// any owner) is shown instead. Its product
//  records (+0x160 + i * 0x28, 0 < product < 1000) become a column of icons
//  at the right edge. +0x83C = the building shown.
// ===========================================================================
void CPlayerPanel::UpdateSelection()
{
    m_upgrade.Init(0, -1000);                          // +0x840 hidden
    m_selected = NULL;
    m_nProd = 0;
    for (int i = 0; i < g_buildingCount[m_player]; ++i) {
        CBuilding* b = GetBuilding(m_player, i);
        if (b && b->m_selected[m_player] && !b->m_destroyed) {
            m_selected = b;
            break;
        }
    }
    // open the box for a newly selected building, close it when
    // nothing is selected (box states, 1 = sliding in, 6 = out)
    if (m_player == g_curProfile) {                    // one info box (+0x960 of each panel; only the local one is drawn)
        if (m_selected) {
            if (s_box.state == 0 || s_box.state == 6 || s_box.sel != m_selected) {
                InfoSelect(m_selected);
                InfoSetState(1);
                InfoSetContent(1, m_selected->m_type);
                m_info.MoveTo(-0x41, 99, 0x0D);
            }
        } else if (s_box.state != 0 && s_box.state != 6) {
            InfoSelect(NULL);
            m_info.MoveTo(-0x41, -0x5B, 0x0D);
            InfoSetState(6);
        }
    }

    m_shownSelected = m_selected != NULL;              // [esp+0x13]
    m_shown = m_selected ? m_selected : const_cast<CBuilding*>(HoveredBuilding());
    CBuilding* const b = m_shown;
    if (!b) return;                                    // +0xB0 = 0

    // per record i a level mark (+0xBC + n * 0x60) and an icon (+0x29C + n * 0x60)
    for (int i = 0; i < 5; ++i) {
        const int product = b->m_productionProduct[i];
        if (product <= 0 || product >= 1000) continue;
        const int n = m_nProd;
        CSowButton& level = m_prodLevel[n];
        CSowButton& icon = m_prod[n];
        if (b->m_productionUpgrades[i] >= b->m_productionParam[i]) {   // +0x17C >= +0x180: maxed
            level.m_disabled = level.m_hidden = true;  // +0x4C / +0x4D
        } else {
            level.m_disabled = level.m_hidden = false;
            level.SetFrames(g_spr_ikonyrpoints[0], g_spr_ikonyrpoints[2]);
        }
        icon.SetFrames(g_spr_ikony[product]);          // product * 4
        icon.m_fOverlay = g_spr_ikonyaura[0];
        icon.m_hidden = icon.m_disabled = false;
        if (i >= b->m_144) {                           // line not running yet
            icon.m_drawMode = level.m_drawMode = 2;
        } else {
            icon.m_drawMode = 0;
            level.m_drawMode = g_research[m_player] >= b->m_productionResearch[i] ? 0 : 2;   // +0x178
        }
        m_prodChoice[n] = i + 1;
        ++m_nProd;
    }

    // centred on the screen, 60 px apart (absolute x)
    int y = (60 - m_nProd * 60) / 2 + g_screenH / 2 + 0x32;
    if (g_screenW == 640) {
        y += 0x0F;
        if (m_nProd >= 4) y += 0x0A;
    }
    for (int n = 0; n < m_nProd; ++n, y += 60) {
        m_prod[n].Init(g_screenW - 0x1C, y);           // icon
        m_prod[n].m_fromRight = false;
        m_prodLevel[n].Init(g_screenW - 0x1C - 0x28, y - 3);   // level mark
        m_prodLevel[n].m_fromRight = false;
    }

    // the rally-point button, for the selected own factories
    // 0x65 / 0x66 / 0x67 / 0x6C, above the first icon
    if (m_nProd > 0 && m_shownSelected && b->m_player == m_player &&
        (b->m_type == 0x65 || b->m_type == 0x66 || b->m_type == 0x67 || b->m_type == 0x6C)) {
        m_upgrade.Init(m_prod[0].m_x + 4, m_prod[0].m_y - 0x29);
        m_upgrade.m_fromRight = false;
    }
}

// 0x1E..0x22 -> the +0x10 slot (jump tables) and icon
static bool SpecialSlot(int id, int& kind, int& icon)
{
    switch (id) {
    case 0x1E: kind = CPlayerPanel::SP_BOMBER;   icon = 0x23; return true;
    case 0x1F: kind = CPlayerPanel::SP_CARRYALL; icon = 0x24; return true;
    case 0x20: kind = CPlayerPanel::SP_FIGHTER;  icon = 0x25; return true;
    case 0x21: kind = CPlayerPanel::SP_TRIPLER;  icon = 0x26; return true;
    case 0x22: kind = CPlayerPanel::SP_METEOR;   icon = 0x27; return true;
    }
    return false;
}

// SpecialCount(id): 0 for other ids
int CPlayerPanel::SpecialCount(int id) const
{
    int kind, icon;
    return SpecialSlot(id, kind, icon) ? m_spCount[kind] : 0;
}

// ===========================================================================
// UseSpecial(id): count - 1 (not below 0); the icon's button shows
//  the new count, or at 0 is removed (the later ones move up)
//  then every button slides to x 0x1F, y 0x3C + i * 0x33 at speed 5
// ===========================================================================
void CPlayerPanel::UseSpecial(int id)
{
    int kind, icon;
    if (!SpecialSlot(id, kind, icon)) return;
    if (--m_spCount[kind] < 0) m_spCount[kind] = 0;
    for (int i = 0; i < m_nSpecial; ++i) {
        if (m_specialId[i] != icon) continue;
        if (m_spCount[kind] > 0) { m_specialNum[i] = m_spCount[kind]; continue; }
        for (int j = i; j < m_nSpecial - 1; ++j) {
            m_special[j]    = m_special[j + 1];
            m_specialId[j]  = m_specialId[j + 1];
            m_specialNum[j] = m_specialNum[j + 1];
        }
        --m_nSpecial;
    }
    for (int i = 0; i < m_nSpecial; ++i) {
        m_special[i].m_tx = 0x1F;
        m_special[i].m_ty = 0x3C + i * 0x33;
        m_special[i].m_speed = 5;
    }
}

void CPlayerPanel::UpdateButtons()
{
    m_spTimer -= g_ticks;
    if (m_spTimer <= 0) m_spTimer = 0;
    m_info.Update();
    m_upgrade.Update();
    m_radar.Update();
    for (int i = 0; i < m_nSentry; ++i) m_sentry[i].Update();
    for (int i = 0; i < m_nProd; ++i) { m_prodLevel[i].Update(); m_prod[i].Update(); }
    for (int i = 0; i < m_nSpecial; ++i) {
        m_special[i].Update();
        m_special[i].m_drawMode = 0;                   // no cool-down: launches are queued
    }
    // sentries the player can't afford (or not allowed) are dimmed
    for (int i = 0; i < m_nSentry; ++i) {
        const int k = m_sentryId[i] - HOVER_SENTRY;
        const bool ok = k >= 0 && k < 5 && g_credits[m_player] >= kSentryCost[k] && m_flags[k];
        m_sentry[i].m_drawMode = ok ? 0 : 2;
    }
    // the box arrived -> open animation / closed
    if (m_player == g_curProfile) {
        if (s_box.state == 1 && m_info.AtTarget()) InfoSetState(2);
        else if (s_box.state == 6 && m_info.AtTarget()) InfoSetState(0);
        InfoTick();
    }
}

// ===========================================================================
// HitTest(mx, my, click) -> hover id
// ===========================================================================
int CPlayerPanel::HitTest(int mx, int my, bool click)
{
    m_hover = HOVER_NONE;
    m_infoLine = -1;                                   // [esp+0x14] = -1
    m_infoLocked = false;                              // [esp+0x18] = 0
    m_hoverLevel = false;
    const bool overInfo = m_info.HitTest(mx, my);
    if (m_radar.HitTest(mx, my) && g_settings[m_player].radar && !overInfo)
        m_hover = HOVER_RADAR;
    if (m_upgrade.HitTest(mx, my))
        m_hover = HOVER_UPGRADE;
    for (int i = 0; i < m_nSentry; ++i)
        if (m_sentry[i].HitTest(mx, my))
            m_hover = m_sentryId[i];
    // per line the level mark (+0xBC), then the unit icon (+0x29C
    // ); both name the line for the info box, with its lock (the
    // icon's draw mode +0x2D8 == 2). Only a click on the level mark upgrades
    // (done in UpdateInGameUI).
    for (int i = 0; i < m_nProd; ++i) {
        const bool locked = m_prod[i].m_drawMode == 2;
        if (m_prodLevel[i].HitTest(mx, my)) {
            m_hover = HOVER_PRODUCE + m_prodChoice[i];
            m_infoLine = i;
            m_infoLocked = locked;
            m_hoverLevel = true;
        }
        if (m_prod[i].HitTest(mx, my)) {
            m_hover = HOVER_PRODUCE + m_prodChoice[i];
            m_infoLine = i;
            m_infoLocked = locked;
            m_hoverLevel = false;
        }
    }
    for (int i = 0; i < m_nSpecial; ++i)
        if (m_special[i].HitTest(mx, my) && m_special[i].m_drawMode == 0)
            m_hover = m_specialId[i];
    // on the info box (+0x960)
    // done by InfoUpdate in UpdateInGameUI
    if (g_prevSelection != -1 && m_chat) {
        // network chat button +0x44 -> HOVER_CHAT (network game only)
    }
    (void)click;
    return m_hover;
}

// ===========================================================================
// DrawMinimap – one pixel per map cell inside the radar frame
// ===========================================================================
void CPlayerPanel::DrawMinimap(WORD* bits, int pitch)
{
    const int x0 = m_radar.m_x + g_screenW + 6;
    const int y0 = m_radar.m_y + 6;
    if (!s_radarJammed)                                // the land's minimap picture radar[5 + land]
    {
        SowFrame f = g_spr_radar[min(5 + g_lastLevel, 39)];
        if (g_gameMode == 2) DrawSprite(x0 + g_scrollX, y0 + g_scrollY, false, f, bits, pitch);
        else                 DrawSpriteAdd(x0 + g_scrollX, y0 + g_scrollY, false, f, bits, pitch);
    }
    else                                               // "no signal" picture
        DrawSprite(x0 - 1 + g_scrollX, y0 - 1 + g_scrollY, false,
                   g_spr_radar[RadarSetA(g_lastLevel) ? 4 : 5], bits, pitch);

    const bool c565 = g_pixelFormat == 2;
    const WORD white = c565 ? 0xFFFF : 0x7FFF;
    const WORD blue  = c565 ? 0x64BF : 0x325F;
    const WORD green = c565 ? 0x07E0 : 0x03E0;
    const WORD grey  = c565 ? 0x8410 : 0x4210;         // add it

    // the view: a rectangle of (screen / 32) cells at scroll / 32, grey added
    int vw = ViewW() / 32 - 1;  if (ViewW() % 32) ++vw;
    int vh = ViewH() / 32;      if (ViewH() % 32) ++vh;
    const int vx = x0 + g_scrollX / 32, vy = y0 + g_scrollY / 32;
    AddRect16(vx, vy, vx + 1, vy + vh, grey, bits, pitch);
    AddRect16(vx + vw, vy, vx + vw + 1, vy + vh, grey, bits, pitch);
    AddRect16(vx + 1, vy, vx + vw, vy + 1, grey, bits, pitch);
    AddRect16(vx + 1, vy + vh - 1, vx + vw, vy + vh, grey, bits, pitch);

    // units: a 5-pixel cross, player 0 blue, player 1 green (player 2 isn't drawn)
    for (int p = 0; p < 2; ++p)
        for (int i = 0; i < g_unitCount[p] && i < MAX_UNITS; ++i) {
            CMobileUnit* u = g_units[p][i];
            if (!u || u->m_dead) continue;
            const int x = x0 + ((unsigned)u->m_x >> 5), y = y0 + ((unsigned)u->m_y >> 5);
            const WORD c = p == 0 ? blue : green;
            FillRect16(x - 1, y, x + 2, y + 1, c, bits, pitch);
            FillRect16(x, y - 1, x + 1, y + 2, c, bits, pitch);
        }

    // buildings: their footprint, shown 45 of every 60 ticks
    s_blink += g_ticks;
    if (s_blink > 600) s_blink -= 600;
    if (s_blink % 60 >= 45) return;
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i) {
            CBuilding* b = GetBuilding(p, i);
            if (!b) continue;
            const WORD c = b->m_player == 0 ? blue : b->m_player == 1 ? green : white;
            FillRect16(x0 + b->m_cx, y0 + b->m_cy, x0 + b->m_cx1, y0 + b->m_cy1, c, bits, pitch);
        }
}

// ===========================================================================
// DrawSpecialCount(x, y, n): digits panel2nu, 5 px apart
// ===========================================================================
static void DrawSpecialCount(int x, int y, int n, WORD* bits, int pitch)
{
    const int h = n / 100, t = (n % 100) / 10, o = n % 10;
    int sx = x + 5 + (o == 1 ? 1 : 0);
    const int sy = y + 12;
    if (h) {
        DrawScreen(sx + 1,  sy, g_spr_panel2nu[h], bits, pitch);
        DrawScreen(sx + 6,  sy, g_spr_panel2nu[t], bits, pitch);
        DrawScreen(sx + 11, sy, g_spr_panel2nu[o], bits, pitch);
    } else if (t) {
        DrawScreen(sx + 4,  sy, g_spr_panel2nu[t], bits, pitch);
        DrawScreen(sx + 9,  sy, g_spr_panel2nu[o], bits, pitch);
    } else
        DrawScreen(sx + 6,  sy, g_spr_panel2nu[o], bits, pitch);
}

// ===========================================================================
// credits of the local player: money[0] + five digits money[1..10]
// ===========================================================================
static void DrawCredits(int x, int y, WORD* bits, int pitch)
{
    int v = min(g_credits[g_curProfile], 999999) % 100000;
    const int d[5] = { v / 10000, v % 10000 / 1000, v % 1000 / 100, v % 100 / 10, v % 10 };
    DrawScreen(x, y, g_spr_money[0], bits, pitch);
    int dx = x + 0x55 - (g_uiLayout == UI_LAYOUT_ENGLISH ? 12 : 0);   // NOT original: English layout
    for (int i = 0; i < 5; ++i, dx += 10)
        DrawScreen(dx, y + 2, g_spr_money[1 + d[i]], bits, pitch);
}

// ===========================================================================
// research of the local player: money[11] + four digits money[12..21]
// ===========================================================================
static void DrawResearch(int x, int y, WORD* bits, int pitch)
{
    int v = min(g_research[g_curProfile], 9999);
    const int d[4] = { v / 1000, v % 1000 / 100, v % 100 / 10, v % 10 };
    DrawScreen(x, y, g_spr_money[11], bits, pitch);
    int dx = x + 0x8A - (g_uiLayout == UI_LAYOUT_ENGLISH ? 52 : 0);   // NOT original: English layout
    for (int i = 0; i < 4; ++i, dx += 9)
        DrawScreen(dx, y + 2, g_spr_money[12 + d[i]], bits, pitch);
}

// ===========================================================================
// bar(x, y, value, pitch, bits, rest): 4 rows, 33 px wide.
//  rest 0: [x, x + value) in yellows; rest 1: [x + value, x + 33) in greys.
//  Colours by pixel format (2 = 565).
// ===========================================================================
static void DrawLineBar(int x, int y, int value, bool rest, WORD* bits, int pitch)
{
    static const WORD k565[2][4] = { { 0xD7F4, 0x960C, 0x6467, 0x3AE3 }, { 0xA534, 0x632C, 0x528A, 0x39C7 } };
    static const WORD k555[2][4] = { { 0x6BF4, 0x4B0C, 0x3227, 0x1D63 }, { 0x5294, 0x318C, 0x294A, 0x1CE7 } };
    const WORD* c = (g_pixelFormat == 2 ? k565 : k555)[rest ? 1 : 0];
    const int x0 = rest ? x + value : x, x1 = rest ? x + 0x21 : x + value;
    for (int r = 0; r < 4; ++r) FillRect16(x0, y + r, x1, y + r + 1, c[r], bits, pitch);
}

// ===========================================================================
// Draw
// ===========================================================================
void CPlayerPanel::Draw()
{
    ScreenLock sc;
    if (!sc.ok) return;
    WORD* const bits = sc.bits;
    const int pitch = sc.pitch;
    if (g_lastLevel && g_settings[m_player].radar) {   // player * 0x20
        m_radar.Draw(bits, pitch);
        DrawMinimap(bits, pitch);
    }
    if (m_nProd > 0 && !m_shown) m_nProd = 0;          // +0x83C
    m_info.Draw(bits, pitch);                          // infobox[0]
    InfoDraw(*this, bits, pitch);                      // at (W + m_info.x, m_info.y)

    for (int i = m_nSentry - 1; i >= 0; --i)
        m_sentry[i].Draw(bits, pitch);
    // per line the icon, its level mark, then a bar under the icon
    // (at icon x - 8, y + 0x15): a running line of a player 0 / 1
    // building (not mine 0x69 / lab 0x6A / wind 0x6B) shows the part still to
    // go of progress +0x16C / target +0x168; the first locked line shows the
    // engineer upgrade progress +0x148 of that target
    bool lockedBar = false;
    for (int i = 0; i < m_nProd; ++i) {
        m_prod[i].Draw(bits, pitch);
        m_prodLevel[i].Draw(bits, pitch);
        const CBuilding* b = m_shown;
        const int slot = m_prodChoice[i] - 1;
        if (!b || slot < 0 || slot >= 5) continue;
        const int target = b->m_productionTarget[slot];
        if (target <= 0) continue;
        const int bx = m_prod[i].m_x - 8, by = m_prod[i].m_y + 0x15;
        if (slot < b->m_144) {
            if ((b->m_player == 0 || b->m_player == 1) &&
                b->m_type != 0x6B && b->m_type != 0x69 && b->m_type != 0x6A)
                DrawLineBar(bx, by, b->m_productionProgress[slot] * 33 / target, true, bits, pitch);
        } else if (!lockedBar) {
            lockedBar = true;
            DrawLineBar(bx, by, b->m_upgradeProgress * 33 / target, false, bits, pitch);
        }
    }
    for (int i = 0; i < m_nSpecial; ++i) {
        m_special[i].Draw(bits, pitch);
        DrawSpecialCount(m_special[i].m_x, m_special[i].m_y, m_specialNum[i], bits, pitch);
    }
    m_upgrade.Draw(bits, pitch);

    // counters: credits once any player has credits or a mine, research once any
    // player has research or a lab
    bool showCredits = false, showResearch = false;
    for (int p = 0; p < MAX_PLAYERS; ++p) {
        if (g_credits[p] > 0)  showCredits = true;
        if (g_research[p] > 0) showResearch = true;
        for (int i = 0; i < g_buildingCount[p]; ++i) {
            CBuilding* b = GetBuilding(p, i);
            if (!b) continue;
            if (b->m_type == 105) showCredits = true;
            if (b->m_type == 106) showResearch = true;
        }
    }
    if (showCredits)  DrawCredits(3, 3, bits, pitch);
    if (showResearch) DrawResearch(showCredits ? 0x99 : 3, 3, bits, pitch);
}

// ===========================================================================
// F1: shortcut card – darkened box, "extras\shortcuts" frame 0, black border
// ===========================================================================
// "Limit MM:SS" at the top, right of the centre
static void DrawTimeLimit()
{
    if (!g_70D70C || g_71CEFB || g_70D710) return;
    std::string text;
    text = StrFormat("Limit %02d:%02d", g_70D718, g_70D714);
    const int x = g_screenW / 2 + 25;

    {
        ScreenLock sc;
        if (!sc.ok) return;
        DarkenRect(x - 2, 4, x + 83, 20, sc.bits, sc.pitch);
    }
    SowSurface* s = ScreenSurface();
    Font_TextOut(s, x + 2, 6, text.c_str(), Courier14(), RGB(0, 0, 0));
    Font_TextOut(s, x + 1, 5, text.c_str(), Courier14(), RGB(255, 255, 255));
}

static void DrawShortcuts()
{
    ScreenLock sc;
    if (!sc.ok) return;
    const int cx = g_screenW / 2, cy = g_screenH / 2;
    const int x0 = cx - 0xEB, y0 = cy - 0xD6, x1 = cx + 0xBE, y1 = cy + 0xC0;
    DarkenRect(x0, y0, x1, y1, sc.bits, sc.pitch);
    DrawSprite(g_scrollX + cx - 0x37, g_scrollY + cy - 0x22, false, g_spr_shortcuts[0], sc.bits, sc.pitch);
    FillRect16(x0, y0, x0 + 1, y1, 0, sc.bits, sc.pitch);   // black border
    FillRect16(x1 - 1, y0, x1, y1, 0, sc.bits, sc.pitch);
    FillRect16(x0, y0, x1, y0 + 1, 0, sc.bits, sc.pitch);
    FillRect16(x0, y1 - 1, x1, y1, 0, sc.bits, sc.pitch);
}

// ===========================================================================
//  Setup, called by the level loader
// ===========================================================================
// After the object lists were rebuilt (multiplayer snapshot): no stale building pointers,
// the info box keeps showing the re-selected building without opening again
void InGameUI_ForgetObjects()
{
    for (int p = 0; p < MAX_PLAYERS; ++p) {
        CPlayerPanel& pn = g_panel[p];
        pn.m_shown = NULL;
        pn.m_selected = NULL;
        for (int i = 0; i < g_buildingCount[p] && !pn.m_selected; ++i) {
            CBuilding* b = GetBuilding(p, i);
            if (b && b->m_selected[p] && !b->m_destroyed) pn.m_selected = b;
        }
    }
    const int me = g_curProfile;
    if ((unsigned)me < MAX_PLAYERS && s_box.sel) s_box.sel = g_panel[me].m_selected;
}

void InitPanels(bool createUnits)
{
    // the .edt flags of players 0 and 1 go to the panels (+0xA5)
    memcpy(g_panel[0].m_flags, g_mission.p0flags, 10);
    memcpy(g_panel[1].m_flags, g_mission.p1flags, 10);
    memset(g_panel[2].m_flags, 0, 10);
    for (int p = 0; p < MAX_PLAYERS; ++p) g_panel[p].Init(p);
    g_showShortcuts = false;                           // (ResetGame)
    g_placeSentry = -1;
    // a new level: the info box closed, no banners, no chat (NOT verified where
    // the original clears them; the box holds a building pointer here)
    s_box.state = 0;  InfoSetState(0);
    s_box.sel = NULL;  s_box.line = -2;
    for (int p = 0; p < MAX_PLAYERS; ++p) { s_eventBar[p].e.clear(); s_eventBar[p].lastX = s_eventBar[p].lastY = -1; }
    s_chatLines.clear();  s_chatTimers.clear();
    s_chatTyping = s_chatCommit = false;  s_chatInput.clear();
    if (!createUnits) return;
    // on panels 0 and 1 (not decoded), then the start air strikes
    for (int p = 0; p < 2; ++p) {
        for (int i = 0; i < g_mission.start1E[p]; ++i) g_panel[p].AddSpecial(0x1E);
        for (int i = 0; i < g_mission.start22[p]; ++i) g_panel[p].AddSpecial(0x22);
        for (int i = 0; i < g_mission.start1F[p]; ++i) g_panel[p].AddSpecial(0x1F);
        for (int i = 0; i < g_mission.start21[p]; ++i) g_panel[p].AddSpecial(0x21);
        for (int i = 0; i < g_mission.start20[p]; ++i) g_panel[p].AddSpecial(0x20);
    }
}

void LevelInitPanels()
{
    for (int p = 0; p < MAX_PLAYERS; ++p) g_panel[p].LevelInit();
}

// ===========================================================================
// the in-game keys of the local player (profile key table +0x64
//  1 = pressed this frame); not run while a chat line is being typed.
//  NOT original: every key is an action (KeyBindings.h, rebindable in Options).
//  Defaults: F1 card (sound 0x20), F2 briefing of the land (state 26, sound 0x32),
//  P pause (state 15), E R T Z U sentry to place (allowed + affordable),
//  Shift + E R T Z U air strike, 1..5 select unit group, Ctrl + 1..5 set / reset
//  group, H / NumPad+ next advancer, Enter chat line, NumPadEnter centre on the
//  selection, Space / NumPad0 last event, Backspace own HQ, Tab next
//  unit hit in the last 180 ticks (+0x5C) centred, NumPad* / NumPad/ / NumPad-
//  select the own units on screen: all / anti-air / ground-attack, NumPad1..9 view
//  bookmarks (Shift stores), Q rally point of the selected factory, ESC menu
//  (state 20), F12 quit, F5 quick load / Shift + F5 quick save.
//  Not reconstructed: X (network selection sync).
// ===========================================================================
enum { SND_KEY_BRIEFING = 0x32 };

static BYTE s_keyPrev[256];                            // NOT original: edges from the DirectInput state
static bool s_keyHit[256];
static int  s_cycleHit = -1;                           // profile +0x2DC  Tab
static int  s_cycleAdv = -1;                           // profile +0x2E0  H / NumPad+
static int  s_bookmark[9][2];                          // profile +0x2E4  NumPad 1..9 view centres
static bool s_bookmarkSet[9];

static void SnapshotKeys()
{
    for (int k = 0; k < 256; ++k) {
        s_keyHit[k] = (g_keys[k] & 0x80) && !(s_keyPrev[k] & 0x80);
        s_keyPrev[k] = g_keys[k];
    }
}
static bool Hit(int action) { return Action_Hit(action, s_keyHit); }

static void CentreOn(int x, int y, int me)             // the view follows
{
    g_Map.SetHome(x, y, me);
    g_Map.ScrollTo(g_Map.m_p08[me], g_Map.m_p14[me], me);
}

// the middle of the bounding box of the player's selected units
static void CentreOnSelection(int me)
{
    bool any = false;
    int x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    for (int i = 0; i < g_unitCount[me]; ++i) {
        CMobileUnit* u = g_units[me][i];
        if (!u || !u->m_selected[me]) continue;
        if (!any) { x0 = x1 = u->m_x; y0 = y1 = u->m_y; any = true; continue; }
        x0 = min(x0, u->m_x); x1 = max(x1, u->m_x);
        y0 = min(y0, u->m_y); y1 = max(y1, u->m_y);
    }
    if (any) CentreOn((x0 + x1) / 2, (y0 + y1) / 2, me);
}

// NumPad* / NumPad/ / NumPad-: own units inside the view (not sentry guns, not
// flying), filtered by the anti-air flag +0x4C (-1 = any); the rest deselected
static void SelectOnScreen(int me, int antiAir)
{
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i)
            if (CBuilding* b = g_buildings[p][i]) b->m_selected[me] = false;
    bool any = false;
    for (int i = 0; i < g_unitCount[me]; ++i) {
        CMobileUnit* u = g_units[me][i];
        if (!u) continue;
        bool sel = !u->m_dead && !u->m_airborne && !(u->m_type >= 0x6D && u->m_type <= 0x71) &&
                   u->m_x >= g_scrollX && u->m_x < g_scrollX + ViewW() &&
                   u->m_y >= g_scrollY && u->m_y < g_scrollY + ViewH() &&
                   (antiAir < 0 || (IsAntiAirType(u->m_type) ? 1 : 0) == antiAir);
        u->m_selected[me] = sel;
        any |= sel;
    }
    if (any) g_Sound.Play(0x3C);                       // the select sound
}

// H / Tab: the next own unit after `idx` matching `ok`, selected alone
template <class F> static bool CycleUnits(int me, int& idx, F ok)
{
    const int n = g_unitCount[me];
    for (int k = 1; k <= n; ++k) {
        const int i = ((idx + k) % n + n) % n;
        CMobileUnit* u = g_units[me][i];
        if (u && !u->m_dead && ok(u)) {
            idx = i;
            SelectOnly(u, me);
            return true;
        }
    }
    return false;
}

// ===========================================================================
//  NOT original: unit groups 1..5 of the local player (Ctrl + 1..5 sets the
//  selected own units, or clears the group when nothing is selected; 1..5
//  selects the group alone). Members are dropped when their unit is deleted
//  (UnitGroups_Forget); a loaded game keeps the unit slots, which resolve once
//  the units are back.
// ===========================================================================
struct GroupMember { CMobileUnit* u; int slot; };
static std::vector<GroupMember> s_group[NUM_UNIT_GROUPS];

static bool MemberAlive(GroupMember& m, int me)
{
    if ((unsigned)m.slot >= (unsigned)g_unitCount[me] || m.slot >= MAX_UNITS) return false;
    if (!m.u) m.u = g_units[me][m.slot];               // slot from a savegame
    return m.u && g_units[me][m.slot] == m.u && !m.u->m_dead;
}

static void PruneGroups(int me)
{
    for (auto& g : s_group)
        for (size_t i = g.size(); i-- > 0;)
            if (!MemberAlive(g[i], me)) g.erase(g.begin() + i);
}

void UnitGroups_Clear()
{
    for (auto& g : s_group) g.clear();
}

void UnitGroups_Forget(CMobileUnit* u)
{
    for (auto& g : s_group)
        for (size_t i = g.size(); i-- > 0;)
            if (g[i].u == u) g.erase(g.begin() + i);
}

static void SetGroup(int me, int k)
{
    std::vector<GroupMember>& g = s_group[k];
    g.clear();
    for (int i = 0; i < g_unitCount[me] && i < MAX_UNITS; ++i) {
        CMobileUnit* u = g_units[me][i];
        if (u && !u->m_dead && u->m_selected[me]) g.push_back(GroupMember{ u, i });
    }
    g_Sound.Play(g.empty() ? 0x27 : 0x3C);             // "no" when cleared, the select sound when set
}

static void SelectGroup(int me, int k)
{
    PruneGroups(me);
    std::vector<GroupMember>& g = s_group[k];
    if (g.empty()) return;
    for (int p = 0; p < MAX_PLAYERS; ++p) {
        for (int i = 0; i < g_buildingCount[p]; ++i)
            if (CBuilding* b = g_buildings[p][i]) b->m_selected[me] = false;
        for (int i = 0; i < g_unitCount[p]; ++i)
            if (CMobileUnit* u = g_units[p][i]) u->m_selected[me] = false;
    }
    for (GroupMember& m : g) m.u->m_selected[me] = true;
    g_placeSentry = -1;                                // leave a sentry / air strike pick, like a selection
    g_Sound.Play(0x3C);
}

// bottom centre: one 48x48 box per non-empty group, the key in the corner and
// the unit count in the middle; a fully selected group is framed brighter
static void DrawUnitGroups(int me)
{
    PruneGroups(me);
    int ids[NUM_UNIT_GROUPS], n = 0;
    for (int k = 0; k < NUM_UNIT_GROUPS; ++k)
        if (!s_group[k].empty()) ids[n++] = k;
    if (!n) return;
    const int kBox = 48, kGap = 6;
    const int x0 = g_screenW / 2 - (n * kBox + (n - 1) * kGap) / 2;
    const int y0 = g_screenH - kBox - 10;
    {
        ScreenLock sc;
        if (!sc.ok) return;
        for (int i = 0; i < n; ++i) {
            const int x = x0 + i * (kBox + kGap);
            DarkenRect(x, y0, x + kBox, y0 + kBox, sc.bits, sc.pitch);
            DarkenRect(x, y0, x + kBox, y0 + kBox, sc.bits, sc.pitch);
        }
    }
    SowSurface* bb = ScreenSurface();
    for (int i = 0; i < n; ++i) {
        const int k = ids[i];
        bool allSel = true;
        for (const GroupMember& m : s_group[k]) allSel &= m.u->m_selected[me];
        const int x = x0 + i * (kBox + kGap);
        RECT r = { x, y0, x + kBox, y0 + kBox };
        ScreenFrame(r, SowSurface::Color(allSel ? RGB(160, 255, 160) : RGB(70, 110, 70)));
        char key[48];
        KeyBind_Text(g_keyBind[ACT_GROUP_SELECT_1 + k][0], key, sizeof key);
        if (!key[0]) sprintf(key, "%d", k + 1);
        RECT kr = { x + 4, y0 + 2, x + kBox - 2, y0 + 16 };
        Font_DrawText(bb, kr, key, TextUi_Font(12), RGB(255, 220, 120), DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
        char cnt[16];
        sprintf(cnt, "%d", (int)s_group[k].size());
        RECT cr = { x, y0 + 10, x + kBox, y0 + kBox };
        OffsetRect(&cr, 1, 1);
        Font_DrawText(bb, cr, cnt, TextUi_Font(20), RGB(0, 0, 0), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        OffsetRect(&cr, -1, -1);
        Font_DrawText(bb, cr, cnt, TextUi_Font(20), allSel ? RGB(255, 255, 255) : RGB(200, 220, 200),
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
}

static void InGameKeys(int me)
{
    CPlayerPanel& pn = g_panel[me];
    if (Hit(ACT_SHORTCUTS)) {
        g_Sound.Play(SND_F1);
        g_showShortcuts = !g_showShortcuts;
    }
    if (Hit(ACT_BRIEFING) && g_lastLevel && g_prevSelection == -1) {   // briefing of this land
        g_Sound.Play(SND_KEY_BRIEFING);
        g_curLand = g_lastLevel;
        SetGameState(26);
    }
    if (Hit(ACT_PAUSE)) SubmitPause(!g_paused);        // multiplayer: anyone, for everybody
    for (int k = 0; k < 5; ++k) {                      // sentries (was 1..5)
        if (Hit(ACT_TURRET_1 + k) && pn.m_flags[k] && g_credits[me] >= kSentryCost[k])
            PickSentry(me, HOVER_SENTRY + k);
        if (Hit(ACT_AIR_1 + k)) PickAirStrike(me, k);  // NOT original: air strikes
    }
    for (int k = 0; k < NUM_UNIT_GROUPS; ++k) {        // NOT original: unit groups
        if (Hit(ACT_GROUP_SET_1 + k)) SetGroup(me, k);
        if (Hit(ACT_GROUP_SELECT_1 + k)) SelectGroup(me, k);
    }
    if (Hit(ACT_NEXT_ADVANCER))                        // next advancer (0x28)
        CycleUnits(me, s_cycleAdv, [](CMobileUnit* u) { return u->m_type == 0x28; });
    if (Hit(ACT_CHAT)) {                               // chat line
        s_chatTyping = true;
        s_chatCommit = false;
        s_chatInput.clear();
        s_chatJustStarted = true;
        return;
    }
    if (Hit(ACT_CENTRE_SELECTION)) CentreOnSelection(me);
    if (Hit(ACT_LAST_EVENT)) {
        int x, y;
        if (LastEventPos(me, &x, &y)) CentreOn(x, y, me);
    }
    if (Hit(ACT_GOTO_HQ))                              // own HQ (0x64)
        for (int i = 0; i < g_buildingCount[me]; ++i) {
            CBuilding* b = g_buildings[me][i];
            if (b && b->m_type == 0x64 && !b->m_destroyed) {
                CentreOn((b->m_cx + b->m_cx1) * 16, (b->m_cy + b->m_cy1) * 16, me);
                break;
            }
        }
    if (Hit(ACT_NEXT_DAMAGED) &&                       // a unit hit lately (+0x5C)
        CycleUnits(me, s_cycleHit, [](CMobileUnit* u) { return u->m_hitTimer > 0; }))
        CentreOnSelection(me);
    if (Hit(ACT_SELECT_SCREEN_ALL))    SelectOnScreen(me, -1);
    if (Hit(ACT_SELECT_SCREEN_AA))     SelectOnScreen(me, 1);
    if (Hit(ACT_SELECT_SCREEN_GROUND)) SelectOnScreen(me, 0);
    if (Hit(ACT_SELECT_SAME_TYPE)) {                   // NOT original: the selected types, on screen
        bool want[256] = {};
        bool any = false;
        for (int i = 0; i < g_unitCount[me]; ++i)
            if (CMobileUnit* u = g_units[me][i])
                if (!u->m_dead && u->m_selected[me]) want[u->m_type & 0xFF] = any = true;
        if (any) {
            for (int p = 0; p < MAX_PLAYERS; ++p)
                for (int i = 0; i < g_buildingCount[p]; ++i)
                    if (CBuilding* b = g_buildings[p][i]) b->m_selected[me] = false;
            for (int i = 0; i < g_unitCount[me]; ++i) {
                CMobileUnit* u = g_units[me][i];
                if (!u) continue;
                u->m_selected[me] = !u->m_dead && want[u->m_type & 0xFF] &&
                    u->m_x >= g_scrollX && u->m_x < g_scrollX + ViewW() &&
                    u->m_y >= g_scrollY && u->m_y < g_scrollY + ViewH();
            }
            g_Sound.Play(0x3C);
        }
    }
    for (int k = 0; k < 9; ++k) {
        if (Hit(ACT_BOOKMARK_SET_1 + k)) {
            s_bookmark[k][0] = g_scrollX + ViewW() / 2;
            s_bookmark[k][1] = g_scrollY + ViewH() / 2;
            s_bookmarkSet[k] = true;
        }
        if (Hit(ACT_BOOKMARK_GO_1 + k) && s_bookmarkSet[k])
            CentreOn(s_bookmark[k][0], s_bookmark[k][1], me);
    }
    if (Hit(ACT_RALLY_POINT)) StartRallyMode(me);
    if (Hit(ACT_STEP_BACK))                            // stopped selected units back one cell
        for (int i = 0; i < g_unitCount[me]; ++i)
            if (CMobileUnit* u = g_units[me][i])
                if (u->m_selected[me]) SubmitStepBack(u);
    if (Hit(ACT_MENU)) SetGameState(20);
    if (Hit(ACT_QUIT)) RequestQuit();
    if (NetGame_Active()) return;                      // no saves in multiplayer
    if (Hit(ACT_QUICK_SAVE)) {                         // quick save (slot 0)
        g_saveMenu.CaptureThumbnail();
        SaveGameSlot("Rychlé ulo" "ení hry", 0);
    }
    if (Hit(ACT_QUICK_LOAD)) LoadGameSlot(0);          // (result ignored)
}

// ===========================================================================
//  Per frame
// ===========================================================================
void UpdateInGameUI()
{
    const int me = g_curProfile;
    if (me < 0 || me >= MAX_PLAYERS) return;
    CPlayerPanel& pn = g_panel[me];

    // the keys unless a chat line is being typed
    // a committed line goes to the chat ("1" / "2" + text, 720 ticks)
    SnapshotKeys();
    s_chatJustStarted = false;
    if (s_chatTyping) {
        if (s_chatCommit) {
            if (NetGame_Active()) {
                if (!s_chatInput.empty()) NetGame_SendChat(s_chatInput);   // shown when the server echoes it
            } else
                AddChatLine(me == 0 ? '1' : '2', s_chatInput);
            s_chatTyping = s_chatCommit = false;
            s_chatInput.clear();
        }
    } else
        InGameKeys(me);
    int team;
    std::string text;
    while (NetGame_PopChat(team, text))
        AddChatLine(team == 0 ? '1' : team == 1 ? '2' : '0', text);
    UpdateChatTimers();

    for (int p = 0; p < MAX_PLAYERS; ++p) g_panel[p].Update();
    const int hover = pn.HitTest(g_mouse.x, g_mouse.y, g_mouse.clicked);
    // Hover(line, +0x04, locked); a product line names its unit type
    int infoId = hover;
    if (pn.m_shown && pn.m_infoLine >= 0 && hover > HOVER_PRODUCE && hover <= HOVER_PRODUCE + 5)
        infoId = HOVER_PRODUCE + pn.m_shown->m_productionProduct[hover - HOVER_PRODUCE - 1];
    InfoHover(pn.m_infoLine, infoId, pn.m_infoLocked);
    // the cursor and the clicks on sentries, air strikes, the minimap and the
    // rally-point button belong to the mouse handler (PlayerInput.cpp)
    // a click on a level mark upgrades that line of the building
    // shown (button +0x44), only the player's own and only a
    // running line (< +0x144); research +0x178 is paid, then the line is upgraded
    if (g_mouse.clicked && pn.m_hoverLevel && hover > HOVER_PRODUCE && hover <= HOVER_PRODUCE + 5 &&
        pn.m_shown && pn.m_shown->m_player == me) {
        const int slot = hover - HOVER_PRODUCE - 1;
        if (slot < pn.m_shown->m_144 && SubmitUpgrade(me, pn.m_shown, slot))
            for (int i = 0; i < pn.m_nProd; ++i)
                if (pn.m_prodChoice[i] == slot + 1) pn.m_prodLevel[i].Press(5);
    }
    UpdateEventBar(me);                                // (mouse handler)
}

void DrawInGameUI()
{
    const int me = g_curProfile;
    if (me < 0 || me >= MAX_PLAYERS) return;
    // the land-1 tutorial hints
    // and FPS are left out
    DrawChat();
    g_panel[me].Draw();
    DrawEventBar(me);
    DrawUnitGroups(me);                                // NOT original
    DrawTooltip(g_panel[me].m_hover);
    DrawTimeLimit();
    if (g_showShortcuts) DrawShortcuts();
}

// true while the mouse is over a panel element (clicks there don't reach the units)
bool MouseOverPanel()
{
    const int me = g_curProfile;
    return me >= 0 && me < MAX_PLAYERS && g_panel[me].m_hover != HOVER_NONE;
}

// ===========================================================================
//  Savegame parts of CGameFrame::Serialize (Decompiled/27_SaveLoad.cpp)
// ===========================================================================
#include "SaveArchive.h"

bool& RadarJammedRef()  { return s_radarJammed; }
int&  MinimapBlinkRef() { return s_blink; }

// CPlayerPanel::Serialize: WORD 2 / 0x41C2, DWORD +0x38, +0x3C
// +0x40 (schema >= 2), DWORD[10] +0x10. +0x38 / +0x3C are the computer player's
// attack mode and its timer (ComputerPlayer.cpp). Loading rebuilds the air
// strike icons with the sound off: AddSpecial then UseSpecial for every id.
void SerializePanel(CSaveAr& ar, int p, int& mode, int& modeTimer)
{
    CPlayerPanel& pn = g_panel[p];
    const int schema = ar.Tag(2, 0x41C2);
    ar.I(mode);
    ar.I(modeTimer);
    if (schema >= 2) ar.I(pn.m_spTimer);
    for (int i = 0; i < 10; ++i) {
        if (i < CPlayerPanel::NUM_SP) ar.I(pn.m_spCount[i]);
        else ar.Skip(0);
    }
    if (ar.St()) return;
    const bool wasActive = g_Sound.m_bActive;
    g_Sound.SetActive(false);
    pn.m_nSpecial = 0;
    static const int kIds[5] = { 0x1E, 0x22, 0x1F, 0x21, 0x20 };
    for (int id : kIds) pn.AddSpecial(id, false);      // silent: only rebuilds the icons
    for (int id : kIds) pn.UseSpecial(id);
    g_Sound.SetActive(wasActive);                      // NOT original: stays off while the game loads
}

// profile: WORD 1 / 0x7B33, DWORD +0x2DC (Tab), +0x32C, +0x330
// +0x2E0 (H), 9 x { +0x2E4, +0x2E8 } NumPad bookmarks, 10 CDWordArrays +0x218
// (unit groups: the port's groups 1..5 as unit slots, the rest empty). Only the local profile's
// values are kept here.
void SerializeProfile(CSaveAr& ar, int p)
{
    ar.Tag(1, 0x7B33);
    const bool me = (p == g_curProfile);
    int cycleHit = me ? s_cycleHit : -1, cycleAdv = me ? s_cycleAdv : -1;
    ar.I(cycleHit);
    ar.Skip(-1);                                       // +0x32C
    ar.Skip(-1);                                       // +0x330
    ar.I(cycleAdv);
    for (int k = 0; k < 9; ++k) {
        int x = g_Map.m_w * MAP_CELL / 2, y = g_Map.m_h * MAP_CELL / 2;   // NOT original: unset -> map centre
        if (me && s_bookmarkSet[k]) { x = s_bookmark[k][0]; y = s_bookmark[k][1]; }
        ar.I(x);  ar.I(y);
        if (!ar.St() && me) { s_bookmark[k][0] = x; s_bookmark[k][1] = y; s_bookmarkSet[k] = true; }
    }
    for (int g = 0; g < 10; ++g) {                     // NOT original: groups 1..5 kept as unit slots
        std::vector<GroupMember>* grp = (me && g < NUM_UNIT_GROUPS) ? &s_group[g] : NULL;
        if (grp && ar.St()) PruneGroups(p);
        int n = grp && ar.St() ? (int)grp->size() : 0;
        ar.I(n);
        if (grp && !ar.St()) grp->clear();
        for (int i = 0; i < n; ++i) {
            int slot = grp && ar.St() ? (*grp)[i].slot : 0;
            ar.I(slot);
            if (grp && !ar.St()) grp->push_back(GroupMember{ NULL, slot });
        }
    }
    if (!ar.St() && me) { s_cycleHit = cycleHit; s_cycleAdv = cycleAdv; }
}

// the event bar: WORD 1 / 0xF8A8, DWORD +4, +8 (last event position)
// count, entries: WORD 2 / 0xD8DB, CString text, x, y, timer
// pending scroll, frame
void SerializeEventBar(CSaveAr& ar, int bar)
{
    CEventBar& b = s_eventBar[bar];
    ar.Tag(1, 0xF8A8);
    ar.I(b.lastX);
    ar.I(b.lastY);
    int n = (int)b.e.size();
    ar.I(n);
    if (!ar.St()) b.e.assign(n > 0 ? n : 0, EventEntry());
    for (int i = 0; i < n; ++i) {
        EventEntry& e = b.e[i];
        ar.Tag(2, 0xD8DB);
        std::string text;
        if (ar.St())
            if (const char* t = EventText(e.frame)) text = t;
        ar.S(text);
        ar.I(e.x);  ar.I(e.y);  ar.I(e.timer);  ar.I(e.pending);  ar.I(e.frame);
    }
}
