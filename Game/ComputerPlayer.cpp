// ComputerPlayer.cpp – the computer opponent, see ComputerPlayer.h.
// Reference: Decompiled/18_ComputerPlayer.cpp
//
// ComputerPlayer      research, attack modes, unit targets, air
//                                   strikes, sentries
// AdvancerOrders      where each idle advancer (0x28) goes
// BuildSentry         one sentry next to the most threatened building
// AirStrikeTarget     an enemy convoy at rest, or the densest enemy spot
// FindTargets         flood fill from a unit: nearest enemy unit
//                                   building and sentry
// NoteAdvancerGone    last 5 cells where the player lost advancers

#include "ComputerPlayer.h"
#include "SowGlobals.h"
#include "Building.h"
#include "Unit.h"
#include "InGameUI.h"
#include "LevelMap.h"
#include "Aircraft.h"
#include "NetSync.h"
#include <math.h>
#include <string.h>

extern int g_lastLevel;                                // the land being played

// ---------------------------------------------------------------------------
//  state
// ---------------------------------------------------------------------------
static int  s_mode[MAX_PLAYERS];                       // panel +0x38: 0 none, 1 HQ
                                                       //   2 sentries, 3 units, 4 buildings first
static int  s_modeTimer[MAX_PLAYERS];                  // panel +0x3C, ticks
static int  s_strikeTimer;                             // (one for all players), ticks
static int  s_lostX[MAX_PLAYERS][6], s_lostY[MAX_PLAYERS][6];   // CArrays + p*0x14
static int  s_lostN[MAX_PLAYERS];

// Random(n): the next entry of the table modulo n, 0 for n == 0
static int Rnd(int n) { return n ? rand() % n : 0; }

static bool IsSentry(int type) { return type >= 0x19 && type <= 0x1D; }

// Units that hunt advancers: +0x4C set by Init (tables
// ) for types 1, 2, 3, 0x2A and 0x6E
static bool IsHunter(int type) { return IsAntiAirType(type); }

// The original tests the attack target id +0x7C == 0. AttackOrder
// clears +0x7C again right away unless the order was forced (Ctrl/Alt) or the
// unit is a 0x2E, so an AI order never blocks the next one. Here a non-forced
// order stays in m_attack (the gun prefers it, see CMobileUnit::Search) - it
// must not count, or a unit that stopped out of range would never be ordered
// again.
static bool HasAttackOrder(const CMobileUnit* u) { return u->m_attack.kind != 0 && u->m_attackForce; }

// Distance(x0, y0, x1, y1): sqrt of the squares
// 200 when either difference is over 200
static int Distance(int x0, int y0, int x1, int y1)
{
    const int dx = abs(x0 - x1), dy = abs(y0 - y1);
    if (dx > 200 || dy > 200) return 200;
    return (int)sqrt((double)(dx * dx + dy * dy));
}

static bool UnitTargetOf(const CMobileUnit* u, CMobileUnit::Target& t)
{
    if (!u) return false;
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_unitCount[p]; ++i)
            if (g_units[p][i] == u) { t.kind = 1; t.player = p; t.slot = i; return true; }
    return false;
}

static bool BuildingTargetOf(const CBuilding* b, CMobileUnit::Target& t)
{
    if (!b) return false;
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i)
            if (g_buildings[p][i] == b) { t.kind = 2; t.player = p; t.slot = i; return true; }
    return false;
}

// ---------------------------------------------------------------------------
//  the building grid: which building covers a cell (the original reads the
//  ground object ids). Rebuilt once per call.
// ---------------------------------------------------------------------------
static CBuilding* s_bgrid[MAP_MAX * MAP_MAX];

static void BuildBuildingGrid()
{
    memset(s_bgrid, 0, sizeof s_bgrid);
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i) {
            CBuilding* b = g_buildings[p][i];
            if (!b || b->m_destroyed) continue;
            for (int x = b->m_cx; x < b->m_cx + b->m_w; ++x)
                for (int y = b->m_cy; y < b->m_cy + b->m_h; ++y)
                    if ((unsigned)x < MAP_MAX && (unsigned)y < MAP_MAX && b->Covers(x, y))
                        s_bgrid[x * MAP_MAX + y] = b;
        }
}

static CBuilding* BuildingAt(int x, int y)
{
    return ((unsigned)x < MAP_MAX && (unsigned)y < MAP_MAX) ? s_bgrid[x * MAP_MAX + y] : NULL;
}

// ---------------------------------------------------------------------------
// (Init): the 8 sentry spots around a
//  building, +0x224 x / +0x244 y. R = cx + w - 1, B = cy + h - 1, M = cy + the
//  row of the first footprint cell. Sentries have none (-1).
// ---------------------------------------------------------------------------
static bool SentrySpots(const CBuilding* b, int xs[8], int ys[8])
{
    if (IsSentry(b->m_type)) return false;
    const int R = b->m_cx + b->m_w - 1, B = b->m_cy + b->m_h - 1;
    int idx = 0;
    const int n = b->m_w * b->m_h;
    while (idx < n && idx < 25 && b->m_mask[idx] != 1) ++idx;
    const int M = b->m_cy + (b->m_w ? idx / b->m_w : 0);
    const int X[8] = { R,     R + 2, R + 2, R,     b->m_cx, b->m_cx - 2, b->m_cx - 2, b->m_cx };
    const int Y[8] = { M - 2, M,     B,     B + 2, B + 2,   B,           M,           M - 2   };
    for (int k = 0; k < 8; ++k) { xs[k] = X[k]; ys[k] = Y[k]; }
    return true;
}

// the y cell of a building's entrance: cy + 1 for 0x1C / 0x1D / 0x6C
// else the first footprint row of the middle column (cy + h/2 when none)
static int EntranceY(const CBuilding* b) { return BuildingEntranceY(b); }

// ===========================================================================
// FindTargets(x, y, player, &unit, &building, &sentry)
//  Flood fill over the ground grid from the unit's cell (stamps from
// walls 0xFFFFFD, at most 8000 cells per ring). A cell holding an
//  object id (>= 0x400000) stops the fill there; when its owner
//  isn't `player`, the first of each class is kept: kind 1 (units) -> unit,
//  kind 2 (buildings) subtype 3 or 6 (the sentries) -> sentry, other
//  buildings -> building.
// ===========================================================================
static void FindTargets(int px, int py, int player,
                        CMobileUnit** unit, CBuilding** building, CBuilding** sentry)
{
    *unit = NULL;  *building = NULL;  *sentry = NULL;
    static int  s_queue[MAP_MAX * MAP_MAX];
    static BYTE s_seen[MAP_MAX * MAP_MAX];
    memset(s_seen, 0, sizeof s_seen);
    const int sx = px >> 5, sy = py >> 5;
    if ((unsigned)sx >= (unsigned)g_mapW || (unsigned)sy >= (unsigned)g_mapH) return;
    int head = 0, tail = 0;
    s_queue[tail++] = sx * MAP_MAX + sy;
    s_seen[sx * MAP_MAX + sy] = 1;
    while (head < tail) {
        const int c = s_queue[head++];
        const int cx = c / MAP_MAX, cy = c % MAP_MAX;
        // neighbours in the order of: x - 1, x + 1, y - 1, y + 1
        const int nx[4] = { cx - 1, cx + 1, cx,     cx     };
        const int ny[4] = { cy,     cy,     cy - 1, cy + 1 };
        for (int k = 0; k < 4; ++k) {
            const int x = nx[k], y = ny[k];
            if ((unsigned)x >= (unsigned)g_mapW || (unsigned)y >= (unsigned)g_mapH) continue;
            const int n = x * MAP_MAX + y;
            if (s_seen[n]) continue;
            s_seen[n] = 1;
            // an object: classify, don't spread
            const DWORD id = g_gridGround1[n];
            CMobileUnit* u = id ? UnitById((int)id) : NULL;
            CBuilding*   b = BuildingAt(x, y);
            if (u) {
                if (u->m_player != player && !*unit) *unit = u;
                continue;
            }
            if (b) {
                if (b->m_player != player) {
                    if (IsSentry(b->m_type)) { if (!*sentry) *sentry = b; }
                    else if (!*building) *building = b;
                }
                continue;
            }
            if (UnitCellBlocked(x, y)) continue;       // 0xFFFFFD
            s_queue[tail++] = n;
        }
        if (*unit && *building && *sentry) return;     // NOT original: the original fills on to the end
    }
}

// ===========================================================================
// (type 0x28 only) the cell goes to the owner's two CArrays; above
//  5 entries the oldest is removed (RemoveAt(0, 1))
// ===========================================================================
void NoteAdvancerGone(const CMobileUnit* u)
{
    if (!u || u->m_type != 0x28 || (unsigned)u->m_player >= MAX_PLAYERS) return;
    const int p = u->m_player;
    int& n = s_lostN[p];
    s_lostX[p][n] = u->m_x >> 5;
    s_lostY[p][n] = u->m_y >> 5;
    ++n;
    if (n > 5) {
        for (int i = 1; i < n; ++i) { s_lostX[p][i - 1] = s_lostX[p][i]; s_lostY[p][i - 1] = s_lostY[p][i]; }
        --n;
    }
}

void ResetComputerPlayers()
{
    memset(s_mode, 0, sizeof s_mode);
    memset(s_modeTimer, 0, sizeof s_modeTimer);
    memset(s_lostN, 0, sizeof s_lostN);
    s_strikeTimer = 0;
}

// ===========================================================================
// AdvancerOrders(p): for every own advancer (0x28) with no order
//  (body +0xE0 == 0, body +0xFC == 0) every building gets a score (+0x264):
//    rand(3); the HQ (100): -10000
//    own:   sentries -10000; others -10000 once every line runs (+0x144 >= +0x140)
//    other: -10000 when it shoots advancers (+0x114 == 1); sentries +2, 0x1A +2
//           more; + its running lines (+0x144)
//    - Distance(advancer cell, building centre)
//    2 for every cell of [p] (advancers lost) within 5 cells
//  The best one (first on ties), unless destroyed (+0x69):
//    own sentry repair
//    own building upgrade
//    other capture
// ===========================================================================
static void AdvancerOrders(int p)
{
    static int s_score[MAX_PLAYERS][MAX_BUILDINGS];    // +0x264
    for (int i = 0; i < g_unitCount[p]; ++i) {
        CMobileUnit* u = g_units[p][i];
        if (!u || u->m_type != 0x28 || !u->m_hasBody || u->m_order != 0 || u->m_engAction != 0) continue;
        const int ux = u->m_x >> 5, uy = u->m_y >> 5;
        for (int q = 0; q < MAX_PLAYERS; ++q)
            for (int k = 0; k < g_buildingCount[q]; ++k) {
                CBuilding* b = GetBuilding(q, k);
                if (!b) continue;
                const int cx = b->m_cx + (b->m_w >> 1), cy = b->m_cy + (b->m_h >> 1);
                int s = Rnd(3);
                if (b->m_type == 100) s = -10000;
                if (b->m_player == p) {
                    if (IsSentry(b->m_type)) s = -10000;
                    else if (b->m_144 >= b->m_productionCount) s = -10000;
                } else {
                    if (b->m_114 == 1) s = -10000;
                    if (IsSentry(b->m_type)) s += 2;
                    if (b->m_type == 0x1A) s += 2;
                    s += b->m_144;
                }
                s -= Distance(ux, uy, cx, cy);
                for (int n = 0; n < s_lostN[p]; ++n)
                    if (abs(s_lostX[p][n] - cx) <= 5 && abs(s_lostY[p][n] - cy) <= 5) s -= 2;
                s_score[q][k] = s;
            }
        CBuilding* best = NULL;
        int bestScore = 0;
        for (int q = 0; q < MAX_PLAYERS; ++q)
            for (int k = 0; k < g_buildingCount[q]; ++k) {
                CBuilding* b = GetBuilding(q, k);
                if (b && (!best || bestScore < s_score[q][k])) { best = b; bestScore = s_score[q][k]; }
            }
        if (!best || best->m_destroyed) continue;
        if (best->m_player == p)
            u->EngineerOrder(best, IsSentry(best->m_type) ? CMobileUnit::ENG_REPAIR : CMobileUnit::ENG_UPGRADE);
        else
            u->EngineerOrder(best, CMobileUnit::ENG_CAPTURE);
    }
}

// ===========================================================================
// the sentry footprint test (as PlayerInput.cpp TestSentryPlacement)
//  inside the map, an own building within two cells, every cell free of units,
//  buildings and terrain
// ===========================================================================
static bool SentryFits(int cx, int cy, int w, int h, int player)
{
    if (cx < 0 || cx + w >= g_mapW || cy < 0 || cy + h >= g_mapH) return false;
    bool nearOwn = false;
    for (int x = cx - 2; x < cx + w + 2 && !nearOwn; ++x)
        for (int y = cy - 2; y < cy + h + 2 && !nearOwn; ++y) {
            if (x < 0 || y < 0 || x >= g_mapW - 1 || y >= g_mapH - 1) continue;
            CBuilding* b = BuildingAt(x, y);
            if (b && b->m_player == player) nearOwn = true;
        }
    if (!nearOwn && !g_71CEFB) return false;
    for (int x = cx; x < cx + w; ++x)
        for (int y = cy; y < cy + h; ++y) {
            const DWORD o = g_gridGround1[x * MAP_MAX + y];
            const bool unit = o >= 1 && o <= 3 * MAX_UNITS;
            if (unit || BuildingAt(x, y) || g_Map.m_ground[x][y] != 0 || g_Map.m_noBuild[x][y] != 0) return false;
        }
    return true;
}

// ===========================================================================
// BuildSentry(p)  (called while credits >= 200)
//  1. every own building but the sentries: threat +0x264 = enemy units minus
//     own units in its cells grown by 4 (enemy types 0x29..0x2D and
//     0x6F..0x71 count twice); +0x268 = 0
//  2. credits >= 400: an enemy advancer at the building's entrance cell
//     (cx + w/2) sets +0x268 = 6, minus 2 for every spot already
//     holding a 0x1A sentry
//  3. the first building holding the highest of both values picks the type:
//       credits <= 1000:  A >  B: A >= 3 0x19, >= 5 0x1B, >= 6 0x1C, >= 7 0x1D
//                         else    B >= 4 0x1A
//       <= 1500:          A >  B: A >= 2 0x19, >= 4 0x1B, >= 5 0x1C, >= 6 0x1D
//                         else    B >= 3 0x1A
//       above:            A >  B: A >= 2 0x1B, >= 4 0x1D;  else B >= 2 0x1A
//  4. down the chain while it can't be paid or isn't allowed (panel +0xA5..):
//       0x1D (1000) -> 0x1C (800) -> 0x1B (600) -> 0x19 (200) -> none;
//       0x1A (400) -> none
//  5. 8 tries at a random spot (+0x224 / +0x244; 0x1C / 0x1D one row up):
// ok -> credits - cost
// ===========================================================================
static void BuildSentry(int p)
{
    struct Entry { CBuilding* b; int x0, y0, x1, y1, count, a, d; };
    static Entry list[MAX_BUILDINGS];
    int n = 0;
    for (int i = 0; i < g_buildingCount[p]; ++i) {
        CBuilding* b = GetBuilding(p, i);
        if (!b || IsSentry(b->m_type)) continue;
        Entry& e = list[n++];
        e.b = b;  e.count = 0;  e.a = 0;  e.d = 0;
        e.x0 = b->m_cx - 4;  e.y0 = b->m_cy - 4;
        e.x1 = b->m_cx + b->m_w + 3;  e.y1 = b->m_cy + b->m_h + 3;
    }
    if (n <= 0) return;
    for (int q = 0; q < MAX_PLAYERS; ++q)
        for (int i = 0; i < g_unitCount[q]; ++i) {
            CMobileUnit* u = g_units[q][i];
            if (!u || u->m_dead) continue;             // NOT original: hulls stay in the list
            const int ux = u->m_x >> 5, uy = u->m_y >> 5;
            for (int k = 0; k < n; ++k) {
                Entry& e = list[k];
                if (ux < e.x0 || ux > e.x1 || uy < e.y0 || uy > e.y1) continue;
                if (u->m_player == p) { --e.count; continue; }
                ++e.count;
                const int t = u->m_type;
                if ((t >= 0x29 && t <= 0x2D) || (t >= 0x6F && t <= 0x71)) ++e.count;
            }
        }
    int best = 0;
    for (int k = 0; k < n; ++k) {
        Entry& e = list[k];
        e.a = e.count;
        if (g_credits[p] >= 400) {
            for (int q = 0; q < MAX_PLAYERS; ++q) {
                if (q == p) continue;
                for (int i = 0; i < g_unitCount[q]; ++i) {
                    CMobileUnit* u = g_units[q][i];
                    if (!u || u->m_type != 0x28) continue;
                    if ((u->m_x >> 5) != e.b->m_cx + (e.b->m_w >> 1)) continue;
                    if ((u->m_y >> 5) != EntranceY(e.b)) continue;
                    e.d = 6;
                    int xs[8], ys[8];
                    if (SentrySpots(e.b, xs, ys))
                        for (int s = 0; s < 8; ++s) {
                            CBuilding* o = BuildingAt(xs[s], ys[s]);       // grid
                            if (o && o->m_type == 0x1A) e.d -= 2;           // kind 2, subtype 6
                        }
                }
            }
        }
        if (best < e.a) best = e.a;
        if (best < e.d) best = e.d;
    }
    Entry* e = &list[n - 1];
    for (int k = 0; k < n; ++k)
        if (best <= list[k].a || best <= list[k].d) { e = &list[k]; break; }

    const int credits = g_credits[p];
    const int A = e->a, D = e->d;
    int type = -1;
    if (credits <= 1000) {
        if (A > D) {
            if (A >= 3) type = 0x19;
            if (A >= 5) type = 0x1B;
            if (A >= 6) type = 0x1C;
            if (A >= 7) type = 0x1D;
        } else if (D >= 4) type = 0x1A;
    } else if (credits <= 1500) {
        if (A > D) {
            if (A >= 2) type = 0x19;
            if (A >= 4) type = 0x1B;
            if (A >= 5) type = 0x1C;
            if (A >= 6) type = 0x1D;
        } else if (D >= 3) type = 0x1A;
    } else {
        if (A > D) {
            if (A >= 2) type = 0x1B;
            if (A >= 4) type = 0x1D;
        } else if (D >= 2) type = 0x1A;
    }
    const BYTE* allowed = g_panel[p].m_flags;          // +0xA5 + (type - 0x19)
    for (;;) {
        if (type == 0x1D) { if (credits >= 1000 && allowed[4]) break; type = 0x1C; }
        if (type == 0x1C) { if (credits >= 800  && allowed[3]) break; type = 0x1B; }
        if (type == 0x1B) { if (credits >= 600  && allowed[2]) break; type = 0x19; }
        if (type == 0x1A) { if (credits >= 400  && allowed[1]) break; return; }
        if (type == 0x19) { if (credits >= 200  && allowed[0]) break; return; }
        return;                                        // -1
    }
    int xs[8], ys[8];
    if (!SentrySpots(e->b, xs, ys)) return;
    const int h = (type == 0x1C || type == 0x1D) ? 2 : 1;
    for (int tries = 0; tries < 8; ++tries) {
        const int k = Rnd(8);
        const int x = xs[k];
        int y = ys[k];
        if (type == 0x1C || type == 0x1D) --y;
        if (!SentryFits(x, y, 1, h, p)) continue;
        if (x == -1 || y == -1) return;
        static const int kCost[5] = { 200, 400, 600, 800, 1000 };
        g_credits[p] -= kCost[type - 0x19];
        CreateBuilding(x, y, p, type, false);
        BuildBuildingGrid();
        return;
    }
}

// ===========================================================================
// AirStrikeTarget(&x, &y, p)
//  An enemy convoy (0x2E) standing at its order's target (body +0x5C / +0x60):
//  its position. Else a heat map of 24-wide 128-pixel cells: own
//  units (not 0x28) -3 centre, -2 left / right, -1 above / below; enemy units
//  w = 1 (2 for a 0x29..0x2D at rest) +3w / +2w / +w. Own units only land in
//  cells 0..0x1E0, enemy ones in 0..0x100. The first highest cell (a signed
//  byte compare from 0) wins when it reached 9: its centre.
// ===========================================================================
static bool AirStrikeTarget(int& tx, int& ty, int p)
{
    for (int q = 0; q < MAX_PLAYERS; ++q) {
        if (q == p) continue;
        for (int i = 0; i < g_unitCount[q]; ++i) {
            CMobileUnit* u = g_units[q][i];
            if (!u || u->m_type != 0x2E || !u->m_hasBody) continue;
            if (u->m_x == u->m_targetX && u->m_y == u->m_targetY) { tx = u->m_x; ty = u->m_y; return true; }
        }
    }
    // NOT original: the grid covers the whole map (128 cells = 32 heat cells a
    // side); the original's 24-wide rows and its enemy cap at cell 0x100 only
    // saw the top of the map, so a base in the south never drew a strike
    enum { HW = MAP_MAX * 32 / 128 };
    static int heat[HW * HW];
    memset(heat, 0, sizeof heat);
    for (int q = 0; q < MAX_PLAYERS; ++q)
        for (int i = 0; i < g_unitCount[q]; ++i) {
            CMobileUnit* u = g_units[q][i];
            if (!u || u->m_dead || u->m_type == 0x28) continue;
            const int cx = (unsigned)u->m_x >> 7, cy = (unsigned)u->m_y >> 7;
            if (cx >= HW || cy >= HW) continue;
            const int ox[5] = { 0, 1, -1, 0, 0 }, oy[5] = { 0, 0, 0, 1, -1 };
            int w = 1;
            const int t = u->m_type;
            if (u->m_player != p && t >= 0x29 && t <= 0x2D && u->m_hasBody &&
                u->m_x == u->m_targetX && u->m_y == u->m_targetY) w = 2;
            const int own[5] = { -3, -2, -2, -1, -1 }, enemy[5] = { 3, 2, 2, 1, 1 };
            for (int k = 0; k < 5; ++k) {
                const int x = cx + ox[k], y = cy + oy[k];
                if ((unsigned)x >= HW || (unsigned)y >= HW) continue;
                heat[x + y * HW] += u->m_player == p ? own[k] : enemy[k] * w;
            }
        }
    int best = 0;
    int bx = -1, by = -1;
    for (int c = 0; c < HW * HW; ++c)
        if (best < heat[c]) { best = heat[c]; bx = c % HW; by = c / HW; }
    if (best < 9) return false;
    tx = bx * 128 + 64;
    ty = by * 128 + 64;
    return true;
}

// NOT original: a landing cell for the AI's carryall - near a random own
// building, with the 3 x 3 cells around it free of terrain, buildings and units
static bool CarryallTarget(int& tx, int& ty, int p)
{
    std::vector<CBuilding*> own;
    for (int i = 0; i < g_buildingCount[p]; ++i)
        if (CBuilding* b = GetBuilding(p, i))
            if (!b->m_destroyed && b->m_hp > 0) own.push_back(b);
    if (own.empty()) return false;
    auto freeCell = [](int x, int y) {
        if (x < 1 || y < 1 || x >= g_mapW - 1 || y >= g_mapH - 1) return false;
        return !UnitCellBlocked(x, y) && g_Map.m_ground[x][y] == 0 && g_Map.m_noLanding[x][y] == 0 &&
               g_gridGround1[x * MAP_MAX + y] == 0;
    };
    for (int attempt = 0; attempt < 8; ++attempt) {
        const CBuilding* b = own[Rnd((int)own.size())];
        for (int k = 0; k < 40; ++k) {             // a cell 2..6 cells beside the footprint
            const int r = 2 + Rnd(5);
            const int cx = b->m_cx - r + Rnd(b->m_w + 2 * r);
            const int cy = b->m_cy - r + Rnd(b->m_h + 2 * r);
            bool ok = true;
            for (int dx = -1; dx <= 1 && ok; ++dx)
                for (int dy = -1; dy <= 1 && ok; ++dy)
                    ok = freeCell(cx + dx, cy + dy);
            if (!ok) continue;
            tx = cx * 32 + 16;  ty = cy * 32 + 16;
            return true;
        }
    }
    return false;
}

// ctor + Init(kind, x, y, p), adds it
// to the aircraft list with the clock (Aircraft.cpp)
static void LaunchAirStrike(int kind, int x, int y, int p)
{
    LaunchAircraft(kind, x, y, p);
    NetSync_NoteLaunch(kind, x, y, p);
}

// ===========================================================================
// ComputerPlayer(p)
// ===========================================================================
void ComputerPlayer(int p)
{
    if ((unsigned)p >= MAX_PLAYERS) return;
    BuildBuildingGrid();

    // research goes into line upgrades while it lasts
    if (g_research[p] > 0) {
        for (int i = 0; i < g_buildingCount[p]; ++i) {
            CBuilding* b = GetBuilding(p, i);
            if (!b) continue;
            for (int line = 0; line < b->m_144 && line < 5; ++line)
                if (b->m_productionUpgrades[line] < b->m_productionParam[line] &&
                    g_research[p] >= b->m_productionResearch[line])
                    b->UpgradeProduction(line);        // pays +0x1C itself
        }
    }

    // the last enemy HQ, the last enemy advancer
    CBuilding*   enemyHQ = NULL;
    CMobileUnit* enemyAdv = NULL;
    for (int q = 0; q < MAX_PLAYERS; ++q)
        for (int i = 0; i < g_buildingCount[q]; ++i) {
            CBuilding* b = GetBuilding(q, i);
            if (b && b->m_type == 100 && b->m_player != p) enemyHQ = b;
        }
    for (int q = 0; q < MAX_PLAYERS; ++q)
        for (int i = 0; i < g_unitCount[q]; ++i) {
            CMobileUnit* u = g_units[q][i];
            if (u && u->m_type == 0x28 && u->m_player != p) enemyAdv = u;
        }

    AdvancerOrders(p);

    // enemy sentries (0x1A counts twice)
    int sentries = 0;
    for (int q = 0; q < MAX_PLAYERS; ++q) {
        if (q == p) continue;
        for (int i = 0; i < g_buildingCount[q]; ++i) {
            CBuilding* b = GetBuilding(q, i);
            if (!b) continue;
            const int t = b->m_type;
            if (t == 0x19 || t == 0x1B || t == 0x1C || t == 0x1D) ++sentries;
            if (t == 0x1A) sentries += 2;
        }
    }

    // the attack mode, picked again when its timer runs out
    int& mode = s_mode[p];
    int& timer = s_modeTimer[p];
    if ((sentries <= 0 && mode == 2) || (sentries > 4 && mode != 2) || mode == 0)
        timer = 0;
    for (int t = 0; t < g_ticks; ++t) {
        if (--timer > 0) continue;
        static const int kMode[4] = { 1, 2, 3, 4 };
        mode = kMode[Rnd(4)];
        timer = 900 + Rnd(600);
        if (sentries <= 0 && mode == 2) mode = 4;
        if (sentries > 4) mode = 2;
    }

    // every idle own unit (not 0x28, not a hunter, no target)
    if (enemyHQ) {
        CMobileUnit::Target hq = { 0, 0, 0 };
        BuildingTargetOf(enemyHQ, hq);
        // NOT original: each idle unit is looked at every 4th frame (a quarter
        // of them per frame), so the flood fills don't pile up in one frame
        static unsigned s_scanPhase[MAX_PLAYERS];
        const unsigned phase = s_scanPhase[p]++ & 3;
        for (int i = 0; i < g_unitCount[p]; ++i) {
            if (((unsigned)i & 3) != phase) continue;
            CMobileUnit* u = g_units[p][i];
            if (!u || u->m_dead || u->m_type == 0x28 || IsHunter(u->m_type) || HasAttackOrder(u)) continue;
            if (!u->m_hasBody || u->m_order != 0) continue;
            CMobileUnit* eu;  CBuilding* eb;  CBuilding* es;
            FindTargets(u->m_x, u->m_y, p, &eu, &eb, &es);
            CMobileUnit::Target t = { 0, 0, 0 };
            bool ok = false;
            if (g_lastLevel == 3 || g_lastLevel == 8) {
                ok = UnitTargetOf(eu, t);
            } else {
                switch (mode) {
                case 1: break;                         // the HQ
                case 2: ok = BuildingTargetOf(es, t) || UnitTargetOf(eu, t) || BuildingTargetOf(eb, t); break;
                case 3: ok = UnitTargetOf(eu, t) || BuildingTargetOf(es, t) || BuildingTargetOf(eb, t); break;
                case 4: ok = BuildingTargetOf(eb, t) || BuildingTargetOf(es, t) || UnitTargetOf(eu, t); break;
                }
            }
            if (!ok) { if (hq.kind == 0) continue; t = hq; }
            u->OrderAttack(t, false);
        }
    }

    // the hunters go after the enemy advancer
    if (enemyAdv) {
        CMobileUnit::Target t = { 0, 0, 0 };
        if (UnitTargetOf(enemyAdv, t))
            for (int i = 0; i < g_unitCount[p]; ++i) {
                CMobileUnit* u = g_units[p][i];
                if (!u || u->m_dead || !IsHunter(u->m_type) || HasAttackOrder(u)) continue;
                if (!u->m_hasBody || u->m_order != 0) continue;
                u->OrderAttack(t, false);
            }
    }

    // per tick, every 600 ticks: an air strike, then sentries
    for (int t = 0; t < g_ticks; ++t) {
        if (s_strikeTimer > 600) s_strikeTimer = 600;
        if (--s_strikeTimer > 0) continue;
        s_strikeTimer = 600;
        // NOT original: the meteors and the carryall join the bomber, fighter
        // and tripler of (Rnd(3)); the pick is among the kinds the
        // AI holds, and a kind without a target leaves the turn to the next one
        static const int kKinds[5] = { AIR_BOMBER, AIR_FIGHTER, AIR_TRIPLER, AIR_METEORS, AIR_CARRYALL };
        int held[5], nHeld = 0;
        for (int k = 0; k < 5; ++k)
            if (g_panel[p].SpecialCount(kKinds[k]) > 0) held[nHeld++] = kKinds[k];
        const int first = Rnd(nHeld);
        for (int k = 0; k < nHeld; ++k) {
            const int kind = held[(first + k) % nHeld];
            int x, y;
            const bool ok = kind == AIR_CARRYALL ? CarryallTarget(x, y, p)       // by an own building
                                                 : AirStrikeTarget(x, y, p);
            if (!ok) continue;
            LaunchAirStrike(kind, x, y, p);
            g_panel[p].UseSpecial(kind);
            break;
        }
        if (g_credits[p] >= 200) {
            BuildSentry(p);
            if (g_credits[p] >= 200) BuildSentry(p);
        }
    }
}

// ===========================================================================
//  Savegame parts (CGameFrame::Serialize): panel +0x38 / +0x3C and the
//  CDWordArrays (DWORD n, DWORD[n] each)
// ===========================================================================
#include "SaveArchive.h"

int& ComputerModeRef(int p)      { return s_mode[p]; }
int& ComputerModeTimerRef(int p) { return s_modeTimer[p]; }

void SerializeComputerLists(CSaveAr& ar, int p)
{
    int* lists[2] = { s_lostX[p], s_lostY[p] };
    int got[2];
    for (int l = 0; l < 2; ++l) {
        int n = s_lostN[p];
        ar.I(n);
        for (int i = 0; i < n; ++i) {
            int v = i < 6 ? lists[l][i] : 0;
            ar.I(v);
            if (!ar.St() && i < 6) lists[l][i] = v;
        }
        got[l] = n;
    }
    if (!ar.St()) {
        int n = got[0] < got[1] ? got[0] : got[1];
        s_lostN[p] = n < 0 ? 0 : (n > 6 ? 6 : n);
    }
}
