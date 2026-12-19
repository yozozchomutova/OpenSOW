// PlayerInput.cpp – the player's mouse handler in the game, see PlayerInput.h
// mouse handler MoveSelected
// SetCursor(mode) building under the cursor
// sentry footprint test (size, cells)
// sentry footprint draw SelectOnly
// buildings: selected = (id == building)
// attack order (Unit.cpp)
#include "PlayerInput.h"
#include "SowGlobals.h"
#include "LoadingScreen.h"
#include "LevelMap.h"
#include "Building.h"
#include "Unit.h"
#include "Projectile.h"
#include "InGameUI.h"
#include "Sound.h"
#include "Aircraft.h"
#include "KeyBindings.h"
#include "NetGame.h"
#include <vector>

extern int g_lastLevel;

// controller state (+ player, local player only)
static int  s_heldFrames;                              // +0x0C
static int  s_moveX, s_moveY;                          // +0x10 / +0x14
static bool s_rValid;                                  // +0x1C
static int  s_rMoveX, s_rMoveY;                        // +0x24 / +0x28
static bool s_dragging;                                // +0x2C
static int  s_pressX, s_pressY;                        // +0x30 / +0x34
static int  s_wx, s_wy, s_cx, s_cy;                    // +0x40 / +0x44 / +0x48 / +0x4C
static int  s_sentryW = 1, s_sentryH = 1;              // +0x1D4 / +0x1D8
static BYTE s_cellState[8];                            // +0x170  1 blocked, 2 free
static bool s_placeOk;                                 // +0x1E0
static int  s_airQueued;                               // strikes sent but not yet applied (net)
static int  s_airType;                                 // +0x1E4
static bool s_airMode;                                 // +0x1E8
static bool s_rallyMode;                               // +0x1E9
static CBuilding* s_rallyBuilding;                     // +0x1EC (id in the original)
static bool s_engineerMode;                            // +0x1F0

// Turret chain: press + drag plans it, the release builds it one by one
static const int kChainDelay = 18;                     // ticks between builds (0.3 s)
struct ChainCell { int cx, cy; bool ok; };
struct SentryChain { int type; std::vector<ChainCell> cells; size_t next; int timer; };
static bool s_chainHold;                               // left button held since a press on the map
static bool s_chainStarted;                            // the start cell is set
static int  s_chainX, s_chainY;                        // start cell
static std::vector<ChainCell> s_chainPlan;             // marks shown while holding
static std::vector<SentryChain> s_chains;              // released chains being built

enum { CUR_ARROW, CUR_NO, CUR_SELECT, CUR_MOVE, CUR_ATTACK, CUR_FORCE, CUR_REPAIR,
       CUR_CAPTURE, CUR_UPGRADE, CUR_RALLY, CUR_AIR };

// +0x50: the handler decides the mode several times per frame; it reaches the
// cursor once at the end so the animation isn't restarted each frame
static int  s_cursorMode = 0;
static void SetCursor(int mode) { s_cursorMode = mode; }
static int  CursorMode() { return s_cursorMode; }

int SentryCost(int type)
{
    return (type >= 0x19 && type <= 0x1D) ? (type - 0x18) * 200 : 0;
}

// sound slots
enum { PI_SND_ENGINEER = 0x36, PI_SND_ENGINEER_GO = 0x37, PI_SND_ATTACK = 0x3B, PI_SND_SELECT = 0x3C,
       PI_SND_MOVE = 0x3D, PI_SND_TARGET = 0x44, PI_SND_SENTRY = 0x48 };

static void ClickEffect(int x, int y, SowFrame* set, int end)
{
    CEffect* e = new CEffect;
    e->Init(x, y, 3, set, 0, end, 1, true);
    e->m_type = 6;                                     // +0x34
    e->m_glow = false;
    AddEffect(e);
}

// ---------------------------------------------------------------------------
//  object lookups
// ---------------------------------------------------------------------------
// building whose footprint covers the cell (grid )
static CBuilding* BuildingAtCell(int cx, int cy)
{
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i) {
            CBuilding* b = g_buildings[p][i];
            if (b && !b->m_destroyed && b->Covers(cx, cy))   // mask cells only
                return b;
        }
    return NULL;
}

static bool UnitTarget(const CMobileUnit* u, CMobileUnit::Target& t)
{
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_unitCount[p]; ++i)
            if (g_units[p][i] == u) { t.kind = 1; t.player = p; t.slot = i; return true; }
    return false;
}

static bool BuildingTarget(const CBuilding* b, CMobileUnit::Target& t)
{
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i)
            if (g_buildings[p][i] == b) { t.kind = 2; t.player = p; t.slot = i; return true; }
    return false;
}

// NOT original: an engineer order as a command (Shift queues it); the sound
// and the blink of are played here
static void EngineerCommand(CMobileUnit* engineer, CBuilding* bld, int type, bool queue)
{
    CMobileUnit::Command c = {};
    c.type = type;
    if (!BuildingTarget(bld, c.target)) return;
    c.bld = bld;
    SubmitOrder(engineer, c, queue);
    if (engineer->m_player == g_curProfile) {
        g_Sound.Play(SFX_TT_DEST);                     // 0x37
        bld->StartBlink();
    }
}

// ===========================================================================
// SelectOnly(id, player) (units) + (buildings)
//  The unit part plays 0x36 when an engineer (type 40) got selected, else 0x3C.
// ===========================================================================
void SelectOnly(void* object, int player)
{
    bool unitSel = false;
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_unitCount[p]; ++i) {
            CMobileUnit* u = g_units[p][i];
            if (!u) continue;
            u->m_selected[player] = (u == object);
            if (u == object) {
                if (u->m_type == 40) g_Sound.Play(PI_SND_ENGINEER);
                else unitSel = true;
            }
        }
    if (unitSel) g_Sound.Play(PI_SND_SELECT);
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i)
            if (CBuilding* b = g_buildings[p][i]) b->m_selected[player] = (b == object);
}

// ===========================================================================
// (sentry footprint) + (cells)
// type 0x19 -> 1x1, 0x1A / 0x1B -> 1x1, 0x1C / 0x1D -> 1x2 cells.
// the footprint must be inside the map and an
//  own building (grid -> owner) must stand within two
//  cells of it; each cell is blocked (1) when a unit, a building
// or the terrain (byte grid) is on it, else free (2).
//  The cheat flag waives the building rule.
// ===========================================================================
static int SentryHeight(int type) { return (type == 0x1C || type == 0x1D) ? 2 : 1; }

// no unit, building, terrain or no-build mark on the cell
static bool SentryCellFree(int x, int y)
{
    const DWORD o = g_gridGround1[x * MAP_MAX + y];
    const bool unit = o >= 1 && o <= 3 * MAX_UNITS;
    return !unit && !BuildingAtCell(x, y) && g_Map.m_ground[x][y] == 0 && g_Map.m_noBuild[x][y] == 0;
}

// Footprint test of a sentry at (cx, cy); cells (optional) get 1 blocked / 2 free
static bool SentryFits(int player, int type, int cx, int cy, BYTE* cells)
{
    const int w = 1, h = SentryHeight(type);
    if (cx < 0 || cx + w >= g_mapW || cy < 0 || cy + h >= g_mapH) return false;

    bool nearOwn = false;
    for (int x = cx - 2; x < cx + w + 2 && !nearOwn; ++x)
        for (int y = cy - 2; y < cy + h + 2 && !nearOwn; ++y) {
            if (x < 0 || y < 0 || x >= g_mapW - 1 || y >= g_mapH - 1) continue;
            CBuilding* b = BuildingAtCell(x, y);
            if (b && b->m_player == player) nearOwn = true;
        }

    bool ok = true;
    int n = 0;
    for (int x = cx; x < cx + w; ++x)
        for (int y = cy; y < cy + h; ++y) {
            if (nearOwn && SentryCellFree(x, y)) { if (cells) cells[n] = 2; }
            else { if (cells) cells[n] = 1; ok = false; }
            ++n;
        }
    return ok;
}

static void TestSentryPlacement(int player)
{
    const int type = g_placeSentry;
    s_sentryW = 1;
    s_sentryH = SentryHeight(type);
    memset(s_cellState, 0, sizeof s_cellState);
    s_placeOk = SentryFits(player, type, s_cx, s_cy, s_cellState);
}

// ===========================================================================
//  Player actions; run in server order in multiplayer (NetGame.cpp)
// ===========================================================================
bool PlaceSentry(int player, int type, int cx, int cy)
{
    if ((unsigned)player >= MAX_PLAYERS || type < 0x19 || type > 0x1D) return false;
    if (!g_panel[player].m_flags[type - 0x19] || g_credits[player] < SentryCost(type)) return false;
    if (!SentryFits(player, type, cx, cy, NULL)) return false;
    g_credits[player] -= SentryCost(type);
    if (!g_remoteSim) CreateBuilding(cx, cy, player, type, false);     // else sent by the server
    g_Sound.PlayExplosion(PI_SND_SENTRY, cx * 32 + 16, cy * 32 + 16);   // (0x48, x, y)
    g_Map.m_dirty = 1;
    return true;
}

// ===========================================================================
//  Turret chain
// ===========================================================================
// furthest step between two turrets that still passes the "own building near" rule
static int ChainReachX() { return 2; }
static int ChainReachY(int type) { return SentryHeight(type) + 1; }

// free spot at (x, y) or one tile around it, in reach of the last turret in `built`
static bool FindChainSpot(int type, const std::vector<ChainCell>& built, int x, int y,
                          int goalX, int goalY, ChainCell& out)
{
    const int h = SentryHeight(type);
    const ChainCell& prev = built.back();
    int best = INT_MAX;
    for (int cx = x - 1; cx <= x + 1; ++cx)
        for (int cy = y - 1; cy <= y + 1; ++cy) {
            if (cx < 0 || cx + 1 >= g_mapW || cy < 0 || cy + h >= g_mapH) continue;
            if (abs(cx - prev.cx) > ChainReachX() || abs(cy - prev.cy) > ChainReachY(type)) continue;
            // nearest to the wanted tile first, then to the goal
            const int off = (cx - x) * (cx - x) + (cy - y) * (cy - y);
            const int score = off * 1000000 + (cx - goalX) * (cx - goalX) + (cy - goalY) * (cy - goalY);
            if (score >= best) continue;
            bool fits = true;
            for (const ChainCell& c : built)
                if (c.cx == cx && abs(c.cy - cy) < h) fits = false;
            for (int i = 0; i < h && fits; ++i) fits = SentryCellFree(cx, cy + i);
            if (!fits) continue;
            best = score;
            out = { cx, cy, true };
        }
    return best != INT_MAX;
}

// turrets at max distance on the line from the start cell to (gx, gy)
static void PlanChain(int type, int gx, int gy)
{
    s_chainPlan.assign(1, { s_chainX, s_chainY, true });
    const int dx = gx - s_chainX, dy = gy - s_chainY;
    const double steps = max(abs(dx) / (double)ChainReachX(), abs(dy) / (double)ChainReachY(type));
    bool blocked = false;
    for (int k = 1; k <= (int)steps; ++k) {
        const int x = s_chainX + (int)floor(dx * k / steps + 0.5);
        const int y = s_chainY + (int)floor(dy * k / steps + 0.5);
        ChainCell c = { x, y, false };
        if (!blocked && !FindChainSpot(type, s_chainPlan, x, y, gx, gy, c)) blocked = true;
        s_chainPlan.push_back(c);                      // red from the first blocked one on
    }
}

static void StopChainHold()
{
    s_chainHold = s_chainStarted = false;
    s_chainPlan.clear();
}

// the marks under the held button; the release queues the white ones
static void UpdateChainHold(int player)
{
    const int type = g_placeSentry;
    if (g_mouse.clicked) { StopChainHold(); s_chainHold = true; }
    if (!s_chainHold) return;
    if (!g_mouse.down && !g_mouse.released) { StopChainHold(); return; }   // release missed (pause)
    if (!s_chainStarted && s_placeOk) {                // starts at the first buildable cell
        s_chainStarted = true;
        s_chainX = s_cx;  s_chainY = s_cy;
    }
    if (s_chainStarted) {
        if (SentryFits(player, type, s_chainX, s_chainY, NULL)) PlanChain(type, s_cx, s_cy);
        else { s_chainStarted = false; s_chainPlan.clear(); }   // the start got blocked
    }
    if (!g_mouse.released) return;
    if (s_chainStarted) {
        SentryChain c = { type, {}, 0, 0 };
        for (const ChainCell& m : s_chainPlan)
            if (m.ok) c.cells.push_back(m);
        s_chains.push_back(c);
        g_placeSentry = -1;
    }
    StopChainHold();
}

// builds the next turret; false = the chain is over
static bool StepChain(int player, SentryChain& c)
{
    if (g_credits[player] < SentryCost(c.type)) return false;
    ChainCell& cell = c.cells[c.next];
    if (c.next > 0) {                                  // something may stand there by now
        const std::vector<ChainCell> built(c.cells.begin(), c.cells.begin() + c.next);
        const ChainCell goal = c.cells.back();
        if (!FindChainSpot(c.type, built, cell.cx, cell.cy, goal.cx, goal.cy, cell)) return false;
    }
    if (!SubmitSentry(player, c.type, cell.cx, cell.cy)) return false;
    c.timer = kChainDelay;
    return ++c.next < c.cells.size();
}

static void UpdateChains(int player)
{
    for (size_t i = 0; i < s_chains.size(); ) {
        SentryChain& c = s_chains[i];
        c.timer -= g_ticks;
        if (c.timer <= 0 && !StepChain(player, c)) s_chains.erase(s_chains.begin() + i);
        else ++i;
    }
}

void PlayerInput_ResetChains()
{
    StopChainHold();
    s_chains.clear();
}

bool OrderAirStrike(int player, int type, int x, int y)
{
    if ((unsigned)player >= MAX_PLAYERS || type < 0x1E || type > 0x22) return false;
    if (g_panel[player].SpecialCount(type) <= 0) return false;
    if (x < 0 || y < 0 || x >= g_mapW * 32 || y >= g_mapH * 32) return false;
    if (g_gridAir0[(x >> 5) * MAP_MAX + (y >> 5)] == 0xFFFFFD) return false;
    QueueAirStrike(type, x, y, player);
    g_panel[player].UseSpecial(type);
    return true;
}

static bool IsFactory(const CBuilding* b)
{
    return b->m_type == 0x65 || b->m_type == 0x66 || b->m_type == 0x67 || b->m_type == 0x6C;
}

bool SetRallyPoint(int player, CBuilding* b, int x, int y)
{
    bool alive = false;                                // the pointer may be gone
    for (int q = 0; q < MAX_PLAYERS && b && !alive; ++q)
        for (int k = 0; k < g_buildingCount[q]; ++k)
            if (g_buildings[q][k] == b) { alive = true; break; }
    if (!alive || b->m_destroyed || b->m_player != player || !IsFactory(b)) return false;
    if (x < 0 || y < 0 || x >= g_mapW * 32 || y >= g_mapH * 32) return false;
    b->m_rallyX = x - x % 32 + 16;                     // +0x2C0
    b->m_rallyY = y - y % 32 + 16;                     // +0x2C4
    return true;
}

// the footprint cells, additive extras\sizer[0] free / [1] blocked
void DrawSentryPlacement(int player)
{
    (void)player;
    if (g_placeSentry < 0) return;
    if (s_chainPlan.empty() && MouseOverPanel()) return;   // drawn only over the map (+0x168 == -1)
    ScreenLock sc;
    if (!sc.ok) return;
    if (!s_chainPlan.empty()) {
        const int h = SentryHeight(g_placeSentry);
        for (const ChainCell& c : s_chainPlan)
            for (int i = 0; i < h; ++i)
                DrawSpriteAdd(c.cx * 32 + 16, (c.cy + i) * 32 + 16, false, g_spr_sizer[c.ok ? 0 : 1], sc.bits, sc.pitch);
        return;
    }
    int n = 0;
    for (int x = s_cx; x < s_cx + s_sentryW; ++x)
        for (int y = s_cy; y < s_cy + s_sentryH; ++y) {
            const BYTE st = s_cellState[n++];
            if (st == 1 || st == 2)
                DrawSpriteAdd(x * 32 + 16, y * 32 + 16, false, g_spr_sizer[st == 2 ? 0 : 1], sc.bits, sc.pitch);
        }
}

// ===========================================================================
// MoveSelected(x, y)
//   1. (x, y) snaps to the centre of its cell
//   2. the selected units with a body go into the list (+0x7C = 0
//      a move cancels the attack target); for the local player the click marker
//      (extras\click, 8 frames) and sound 0x3D
//   3. each unit's target = (x, y) + (its cell - the centre of the group's cell
//      bounding box) * 32: the group keeps its formation. A target in column /
//      row 0, outside the map or on terrain (grid == 0xFFFFFD) becomes (x, y)
//   4. claim grid: each unit claims its target cell, then - repeated
//      until nothing moves - each unit steps one cell at a time toward the
//      clicked cell in x, then in y, while the next cell is unclaimed
//   5. SetOrder(1, target) for each; type 0x2E stays put on lands 3 and 8
//  Network games send the order instead (SubmitOrder).
// ===========================================================================
void MoveSelected(int player, int x, int y, bool queue)
{
    if ((unsigned)player >= MAX_PLAYERS) return;
    x = x - x % 32 + 16;
    y = y - y % 32 + 16;

    std::vector<CMobileUnit*> sel;
    for (int i = 0; i < g_unitCount[player]; ++i) {
        CMobileUnit* u = g_units[player][i];
        if (u && u->m_selected[player] && u->m_hasBody && !u->m_dead)
            sel.push_back(u);                          // +0x7C cleared by the move command

    }
    if (sel.empty()) return;
    if (player == g_curProfile) {
        ClickEffect(x, y, g_spr_click, 8);
        g_Sound.Play(PI_SND_MOVE);
    }

    // NOT original: a queued move (Shift) keeps the formation from where each
    // unit will be at the end of its command list
    std::vector<POINT> from(sel.size());
    for (size_t i = 0; i < sel.size(); ++i) {
        int px = sel[i]->m_x, py = sel[i]->m_y;
        if (queue) sel[i]->PlannedPos(px, py);
        from[i].x = px;  from[i].y = py;
    }
    int minX = from[0].x >> 5, maxX = minX, minY = from[0].y >> 5, maxY = minY;
    for (const POINT& f : from) {
        const int cx = f.x >> 5, cy = f.y >> 5;
        minX = min(minX, cx); maxX = max(maxX, cx);
        minY = min(minY, cy); maxY = max(maxY, cy);
    }
    const int midX = minX + (maxX - minX) / 2, midY = minY + (maxY - minY) / 2;

    std::vector<POINT> tgt(sel.size());
    for (size_t i = 0; i < sel.size(); ++i) {
        int tx = ((from[i].x >> 5) - midX) * 32 + x;
        int ty = ((from[i].y >> 5) - midY) * 32 + y;
        if ((unsigned)tx < 32 || (unsigned)tx >> 5 >= (unsigned)g_mapW) tx = x;
        if ((unsigned)ty < 32 || (unsigned)ty >> 5 >= (unsigned)g_mapH) ty = y;
        if (g_gridGround0[(tx >> 5) * MAP_MAX + (ty >> 5)] == 0xFFFFFD) { tx = x; ty = y; }
        tgt[i].x = tx;  tgt[i].y = ty;
    }

    static CMobileUnit* claim[MAP_MAX * MAP_MAX];
    auto at = [&](int cx, int cy) -> CMobileUnit*& {
        static CMobileUnit* dummy;
        if ((unsigned)cx >= MAP_MAX || (unsigned)cy >= MAP_MAX) { dummy = (CMobileUnit*)1; return dummy; }
        return claim[cx * MAP_MAX + cy];
    };
    for (size_t i = 0; i < sel.size(); ++i) at(tgt[i].x >> 5, tgt[i].y >> 5) = sel[i];

    const int tcx = x >> 5, tcy = y >> 5;
    bool moved;
    do {
        moved = false;
        for (size_t i = 0; i < sel.size(); ++i) {
            int cx = tgt[i].x >> 5, cy = tgt[i].y >> 5;
            while (cx != tcx) {                        // toward the clicked column
                const int nx = cx < tcx ? cx + 1 : cx - 1;
                if (at(nx, cy)) break;
                at(nx, cy) = sel[i];  at(cx, cy) = NULL;
                cx = nx;  tgt[i].x = cx * 32 + 16;  moved = true;
            }
            while (cy != tcy) {                        // toward the clicked row
                const int ny = cy < tcy ? cy + 1 : cy - 1;
                if (at(cx, ny)) break;
                at(cx, ny) = sel[i];  at(cx, cy) = NULL;
                cy = ny;  tgt[i].y = cy * 32 + 16;  moved = true;
            }
        }
    } while (moved);
    for (size_t i = 0; i < sel.size(); ++i) at(tgt[i].x >> 5, tgt[i].y >> 5) = NULL;

    for (size_t i = 0; i < sel.size(); ++i) {
        if ((g_lastLevel == 3 || g_lastLevel == 8) && sel[i]->m_type == 0x2E) continue;
        CMobileUnit::Command c = {};
        c.type = CMobileUnit::CMD_MOVE;  c.x = tgt[i].x;  c.y = tgt[i].y;
        SubmitOrder(sel[i], c, queue);
    }
}

// ===========================================================================
//  Panel clicks (jump tables on hover - 0x19)
// ===========================================================================
static void PanelClick(int player, int hover)
{
    CPlayerPanel& pn = g_panel[player];
    const bool rel = g_mouse.released;                 // +0x0B
    if (hover >= HOVER_SENTRY && hover < HOVER_SENTRY + 5) {
        if (rel && g_credits[player] >= SentryCost(hover)) {
            s_airMode = false;
            SelectOnly(NULL, player);
            g_placeSentry = hover;                     // +0x16C
            s_rallyMode = false;
        }
    } else if (hover >= HOVER_SPECIAL && hover < HOVER_SPECIAL + 5) {
        if (rel) {
            s_airType = 0x1E + (hover - HOVER_SPECIAL);
            s_airMode = true;
            s_airQueued = 0;
            g_placeSentry = -1;
            s_rallyMode = false;
        }
    } else if (hover == 0x72) {                        // cancel
        if (rel) { s_airMode = false; g_placeSentry = -1; s_rallyMode = false; }
    } else if (hover == HOVER_RADAR) {                 // the minimap
        if (g_mouse.down) {
            const int ox = pn.m_radar.m_x + g_screenW + 6, oy = pn.m_radar.m_y + 6;
            g_Map.ScrollTo((g_mouse.x - ox) * 32 - ViewW() / 2,
                           (g_mouse.y - oy) * 32 - ViewH() / 2, player);
            s_moveX = s_moveY = -20000;                // no drag box from here
        }
        if (g_mouse.rreleased && player == g_curProfile)
            ToggleRadarPicture();
    } else if (hover == HOVER_UPGRADE) {               // rally-point button
        if (rel)
            for (int i = 0; i < g_buildingCount[player]; ++i) {
                CBuilding* b = g_buildings[player][i];
                if (!b || !b->m_selected[player]) continue;
                if (b->m_type == 0x65 || b->m_type == 0x66 || b->m_type == 0x67 || b->m_type == 0x6C) {
                    s_rallyMode = true;
                    s_rallyBuilding = b;
                    s_airMode = false;
                    g_placeSentry = -1;
                }
            }
    }
}

// ===========================================================================
//  Keyboard parts of that change the cursor mode
// ===========================================================================
// keys 1..5 - the sentry to place (air mode off, units deselected)
void PickSentry(int player, int type)
{
    s_airMode = false;                                 // +0x1E8
    SelectOnly(NULL, player);
    g_placeSentry = type;                              // +0x16C
    s_rallyMode = false;                               // +0x1E9
}

// NOT original: Shift + 1..5 - the air strike of that panel button (top first),
// as a click on it would
void PickAirStrike(int player, int slot)
{
    const CPlayerPanel& pn = g_panel[player];
    if (slot < 0 || slot >= pn.m_nSpecial) return;
    const int icon = pn.m_specialId[slot];
    if (icon < HOVER_SPECIAL || icon >= HOVER_SPECIAL + 5) return;
    s_airType = 0x1E + (icon - HOVER_SPECIAL);
    s_airMode = true;
    s_airQueued = 0;
    g_placeSentry = -1;
    s_rallyMode = false;
}

// R: the rally point of the selected own factory (0x65 / 0x66 / 0x67 / 0x6C)
void StartRallyMode(int player)
{
    for (int i = 0; i < g_buildingCount[player]; ++i) {
        CBuilding* b = g_buildings[player][i];
        if (!b || !b->m_selected[player] || b->m_destroyed) continue;
        if (b->m_type == 0x65 || b->m_type == 0x66 || b->m_type == 0x67 || b->m_type == 0x6C) {
            s_rallyMode = true;
            s_airMode = false;
            s_rallyBuilding = b;                       // +0x1EC
            g_placeSentry = -1;
        }
    }
}

// ===========================================================================
// the mouse handler (local player)
// ===========================================================================
static const CBuilding* s_hoverBuilding = NULL;
const CBuilding* HoveredBuilding() { return s_hoverBuilding; }

void PlayerInput_ForgetObjects()
{
    s_hoverBuilding = NULL;
    s_rallyBuilding = NULL;
    s_rallyMode = false;
}

static void MouseHandler(int player);
void UnitsMouseInput(int player)
{
    s_hoverBuilding = NULL;
    s_cursorMode = g_cursorVariant;
    MouseHandler(player);
    if ((unsigned)player < MAX_PLAYERS) UpdateChains(player);
    SetGameCursorVariant(s_cursorMode);
}

static void MouseHandler(int player)
{
    if ((unsigned)player >= MAX_PLAYERS) return;

    // button bookkeeping (+0x08..+0x28)
    if (g_mouse.clicked) { s_heldFrames = 0; s_moveX = s_moveY = 0; }
    if (g_mouse.down) { ++s_heldFrames; s_moveX += abs(g_mouse.dx); s_moveY += abs(g_mouse.dy); }
    if (g_mouse.rclicked) { s_rValid = true; s_rMoveX = s_rMoveY = 0; }
    if (g_mouse.rdown) {
        s_rMoveX += abs(g_mouse.dx);  s_rMoveY += abs(g_mouse.dy);
        if (s_rMoveX > 4 || s_rMoveY > 4) s_rValid = false;
    }
    // event bar, view bookkeeping (not reconstructed)
    g_Map.UpdateShake(player);                         // camera shake, before edge scrolling

    SetCursor(CUR_ARROW);
    if (g_placeSentry == -1) StopChainHold();
    // RMB while holding cancels only the chain, the turret stays picked
    if (s_chainHold && g_mouse.rclicked) { StopChainHold(); s_rValid = false; }
    // RMB click (moved at most 4 px) cancels the air strike, sentry and rally modes
    if (g_mouse.rreleased && s_rValid) {
        s_airMode = false;
        g_placeSentry = -1;
        s_rallyMode = false;
    }

    // edge scrolling: 4 px borders, mouse scroll speed (profile +0x10) per tick
    int ex = 0, ey = 0;
    if (g_mouse.x < 4) ex = -1;
    if (g_mouse.x > g_screenW - 5) ex = 1;
    if (g_mouse.y < 4) ey = -1;
    if (g_mouse.y > g_screenH - 5) ey = 1;
    static const int kEdge[3][3] = {                   // [ey + 1][ex + 1]
        { 11, 18, 12 }, { 16, CUR_ARROW, 17 }, { 14, 15, 13 } };
    if (ex || ey) SetCursor(kEdge[ey + 1][ex + 1]);
    const int speed = g_settings[g_curProfile].mouseScroll * g_ticks;
    if (ex || ey) g_Map.ScrollBy(speed * ex, speed * ey, player);
    // RMB held: the mouse motion scrolls the map
    if (g_mouse.rdown && (g_mouse.dx || g_mouse.dy))
        g_Map.ScrollBy(g_mouse.dx, g_mouse.dy, player);
    // wheel over the map: zoom around the cursor
    if (g_mouse.wheel && g_panel[player].m_hover == HOVER_NONE)
        ZoomView(g_mouse.wheel, g_mouse.x, g_mouse.y, player);

    // world position (+0x40 / +0x44), clamped to the map, and its cell
    s_wx = max(0, min(g_mapW * 32 - 1, MouseWorldX()));
    s_wy = max(0, min(g_mapH * 32 - 1, MouseWorldY()));
    s_cx = s_wx >> 5;  s_cy = s_wy >> 5;

    // the panel (already ran in UpdateInGameUI)
    const int hover = (s_dragging || s_chainHold) ? HOVER_NONE : g_panel[player].m_hover;
    if (hover != HOVER_NONE) {
        SetCursor(CUR_ARROW);
        PanelClick(player, hover);
        if (s_airMode) SetCursor(CUR_AIR);
        if (g_placeSentry != -1 && g_placeSentry == hover) SetCursor(CUR_ARROW);
        if (s_rallyMode) SetCursor(CUR_RALLY);
        TestSentryPlacement(player);
        return;
    }
    if (g_placeSentry != -1) TestSentryPlacement(player);

    // air strike target
    if (s_airMode) {
        const bool blocked = g_gridAir0[s_cx * MAP_MAX + s_cy] == 0xFFFFFD;      // air grid
        if (g_mouse.released && !blocked) {
            s_airMode = false;
            const bool sent = SubmitAirStrike(player, s_airType, s_wx, s_wy);
            if (sent && NetGame_Active()) ++s_airQueued;
            // Shift keeps the air strike selected while that type is left
            if (Action_Down(ACT_QUEUE_ORDER) &&
                g_panel[player].SpecialCount(s_airType) - s_airQueued > 0)
                s_airMode = true;
            if (player == g_curProfile) {
                ClickEffect(s_wx, s_wy, g_spr_cross_as, 0x14);
                g_Sound.Play(PI_SND_TARGET, s_wx, s_wy);
            }
        }
        SetCursor(s_airMode && blocked ? CUR_NO : CUR_AIR);
        return;
    }
    if (CursorMode() == CUR_AIR) return;

    // sentry placement
    if (g_placeSentry != -1) {
        UpdateChainHold(player);
        SetCursor(CUR_ARROW);
        return;
    }

    // rally point
    if (s_rallyMode) {
        if (g_mouse.released && !BuildingAtCell(s_cx, s_cy)) {
            s_rallyMode = false;
            SetCursor(CUR_AIR);
            if (SubmitRally(player, s_rallyBuilding, s_wx, s_wy) && player == g_curProfile) {
                ClickEffect(s_wx - s_wx % 32 + 16, s_wy - s_wy % 32 + 16, g_spr_cross_rp, 0x14);
                g_Sound.Play(PI_SND_TARGET);
            }
        }
        if (s_rallyMode) { SetCursor(BuildingAtCell(s_cx, s_cy) ? CUR_NO : CUR_RALLY); return; }
    }

    // drag box
    if (g_mouse.clicked) {
        s_dragging = false;
        s_pressX = s_wx;  s_pressY = s_wy;
    }
    if (g_mouse.down && (s_moveX > 16 || s_moveY > 16) &&
        (CursorMode() == CUR_ARROW || s_heldFrames > 5))
        s_dragging = true;
    const bool shift = Action_Down(ACT_QUEUE_ORDER);   // keys +0x8E / +0x9A (NOT original: bindable)
    if (s_dragging) {
        if (g_mouse.released) {
            for (int p = 0; p < MAX_PLAYERS; ++p)      // buildings only
                for (int i = 0; i < g_buildingCount[p]; ++i)
                    if (CBuilding* b = g_buildings[p][i]) b->m_selected[player] = false;
            s_dragging = false;
            bool any = false;
            for (int p = 0; p < MAX_PLAYERS; ++p)      // every player's units (no owner test)
                for (int i = 0; i < g_unitCount[p]; ++i) {
                    CMobileUnit* u = g_units[p][i];
                    if (!u) continue;
                    if (u->m_type == 40) { u->m_selected[player] = false; continue; }
                    if (u->m_airborne || u->m_dead || (u->m_type >= 0x6D && u->m_type <= 0x71)) continue;
                    if (u->BoxTest(s_pressX, s_pressY, s_wx, s_wy)) { u->m_selected[player] = true; any = true; }
                    else if (!shift) u->m_selected[player] = false;
                }
            if (any) g_Sound.Play(PI_SND_SELECT);
        }
        return;
    }

    // what is under the cursor
    CMobileUnit* engineer = NULL;                      // a selected own type 40
    for (int i = 0; i < g_unitCount[player] && !engineer; ++i) {
        CMobileUnit* u = g_units[player][i];
        if (u && u->m_type == 40 && u->m_selected[player]) engineer = u;
    }
    // while a sentry is being placed (+0x16C != -1) the arrow
    // else the cell under the cursor (+0x48 / +0x4C) of the map's layer is
    // tested: the ground layer (map +0x80CC, terrain + building
    // ids stamped) without an advancer, the air layer (map
    // +0x180CC) with one selected - the advancer flies, so only
    // what blocks the air stops it. Nonzero: cursor 1 (not allowed).
    // NOT original: buildings aren't stamped into m_ground here, so the
    // ground test adds BuildingAtCell.
    if (g_placeSentry != -1)
        SetCursor(CUR_ARROW);
    else if ((unsigned)s_cx < MAP_MAX && (unsigned)s_cy < MAP_MAX) {
        const bool blocked = engineer ? g_Map.m_air[s_cx][s_cy] != 0
                                      : (g_Map.m_ground[s_cx][s_cy] != 0 || BuildingAtCell(s_cx, s_cy));
        if (blocked) SetCursor(CUR_NO);
    }
    CBuilding* bld = BuildingAtCell(s_cx, s_cy);
    s_hoverBuilding = bld;
    CMobileUnit* unit = NULL;                          // the last player with a hit wins
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_unitCount[p]; ++i) {
            CMobileUnit* u = g_units[p][i];
            if (u && u->HitTest(s_wx, s_wy)) { unit = u; break; }
        }

    // RMB click: toggle the engineer mode on an own building, else deselect all
    if (g_mouse.rreleased && s_rMoveX < 16 && s_rMoveY < 16) {
        if (engineer && bld && bld->m_player == player) s_engineerMode = !s_engineerMode;
        else SelectOnly(NULL, player);
    }

    bool anySel = false;
    for (int i = 0; i < g_unitCount[player] && !anySel; ++i)
        if (g_units[player][i] && g_units[player][i]->m_selected[player]) anySel = true;
    const bool force = Action_Down(ACT_FORCE_ATTACK);  // Ctrl / Alt +0x81 / +0x101 / +0x9C / +0x11C (bindable)

    if (unit) {
        if (unit->m_player == player && !force) {     // own unit: select
            SetCursor(CUR_SELECT);
            if (g_mouse.released) {
                if (!shift) SelectOnly(unit, player);
                else if (!unit->m_airborne) {
                    unit->m_selected[player] = !unit->m_selected[player];
                    if (unit->m_selected[player]) g_Sound.Play(PI_SND_SELECT);
                }
            }
        } else if (engineer && !unit->m_airborne) {
            SetCursor(CUR_MOVE);                       // the engineer doesn't attack
        } else if (anySel) {
            SetCursor(force ? CUR_FORCE : CUR_ATTACK);
            if (g_mouse.released) {
                CMobileUnit::Target t;
                bool ordered = false;
                if (UnitTarget(unit, t))
                    for (int i = 0; i < g_unitCount[player]; ++i) {
                        CMobileUnit* u = g_units[player][i];
                        if (!u || !u->m_selected[player] || u == unit) continue;
                        CMobileUnit::Command c = {};
                        c.type = CMobileUnit::CMD_ATTACK;  c.target = t;  c.force = force;
                        SubmitOrder(u, c, shift);
                        ordered = true;
                    }
                if (ordered) {
                    if (player == g_curProfile) unit->StartBlink();
                    g_Sound.Play(PI_SND_ATTACK);
                }
            }
        }
    } else if (bld) {
        if (bld->m_player == player && !force) {
            if (!engineer) {
                SetCursor(CUR_SELECT);
                if (g_mouse.clicked) SelectOnly(bld, player);   // on the press
            } else {
                // engineer: repair or upgrade; sentries and
                // the engineer mode prefer repair. The HQ (100) takes neither.
                SetCursor(CUR_MOVE);
                if (bld->m_type != 100) {
                    const bool sentry = bld->m_type >= 0x19 && bld->m_type <= 0x1D;
                    // NOT original: repair is always offered, even at full hp (the
                    // advancer then guards the building); a damaged building still
                    // takes repair before upgrade in the sentry / engineer mode
                    const bool damaged = bld->m_hp < bld->m_maxHp;
                    const bool canUpgrade = bld->m_144 < bld->m_productionCount;
                    int mode;
                    if (sentry || s_engineerMode) mode = damaged ? CUR_REPAIR : canUpgrade ? CUR_UPGRADE : CUR_REPAIR;
                    else                          mode = canUpgrade ? CUR_UPGRADE : CUR_REPAIR;
                    if (mode) {
                        SetCursor(mode);
                        if (g_mouse.released)  // (sound 0x37, blink)
                            EngineerCommand(engineer, bld, mode == CUR_REPAIR ? CMobileUnit::CMD_REPAIR
                                                                              : CMobileUnit::CMD_UPGRADE, shift);
                    }
                }
            }
        } else {
            SetCursor(CUR_ARROW);
            if (engineer) {
                SetCursor(CUR_CAPTURE);                // capture
                if (g_mouse.released)          // (sound 0x37, blink)
                    EngineerCommand(engineer, bld, CMobileUnit::CMD_CAPTURE, shift);
            } else if (anySel) {
                SetCursor(force ? CUR_FORCE : CUR_ATTACK);
                if (g_mouse.released) {
                    CMobileUnit::Target t;
                    bool ordered = false;
                    if (BuildingTarget(bld, t))
                        for (int i = 0; i < g_unitCount[player]; ++i) {
                            CMobileUnit* u = g_units[player][i];
                            if (!u || !u->m_selected[player]) continue;
                            CMobileUnit::Command c = {};
                            c.type = CMobileUnit::CMD_ATTACK;  c.target = t;  c.force = force;
                            SubmitOrder(u, c, shift);
                            ordered = true;
                        }
                    if (ordered) {
                        if (player == g_curProfile) bld->StartBlink();
                        g_Sound.Play(PI_SND_ATTACK);
                    }
                }
            }
        }
    } else if (CursorMode() != CUR_NO) {
        if (anySel) SetCursor(CUR_MOVE);
    }

    // a left click with the move cursor
    if (CursorMode() == CUR_MOVE && g_mouse.released && !s_dragging)
        MoveSelected(player, s_wx, s_wy, Action_Down(ACT_QUEUE_ORDER));
}

// The drag rectangle (NOT original drawing: screen lines)
void DrawSelection(int player)
{
    (void)player;
    if (s_dragging && g_mouse.down) {
        // world view coordinates (drawn inside BeginWorldView)
        const int x0 = s_pressX - g_scrollX, y0 = s_pressY - g_scrollY;
        const int x1 = MouseWorldX() - g_scrollX, y1 = MouseWorldY() - g_scrollY;
        const WORD white = SowSurface::Color(RGB(255, 255, 255));
        ScreenLine(x0, y0, x1, y0, white);
        ScreenLine(x1, y0, x1, y1, white);
        ScreenLine(x1, y1, x0, y1, white);
        ScreenLine(x0, y1, x0, y0, white);
    }
}
