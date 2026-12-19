// NetSync.cpp - see NetSync.h
#include "NetSync.h"
#include "SowGlobals.h"
#include "GameFrame.h"
#include "LevelMap.h"
#include "Building.h"
#include "Unit.h"
#include "Aircraft.h"
#include "InGameUI.h"
#include "PlayerInput.h"
#include <cstdlib>
#include <cstring>

using NetProto::Reader;
using NetProto::Writer;

enum { POS_TICKS = 30,          // a moving unit's position is sent this often
       SETTLED_TICKS = 45,      // no newer position for this long: the last one is exact
       ORDER_GRACE = 45,        // after a local order the server's answer is still on its way
       MOVE_TOLERANCE = 20 };   // pixels a moving unit may be off

enum UnitFlag : uint8_t { U_NEW = 1, U_HP = 2, U_POS = 4, U_ORDER = 8, U_ATTACK = 16, U_ENGINEER = 32, U_DEAD = 64 };
enum BuildingFlag : uint8_t { B_NEW = 1, B_HP = 2, B_PRODUCTION = 4, B_DESTROYED = 8, B_GONE = 16, B_RALLY = 32 };
enum PlayerFlag : uint8_t { P_MONEY = 1, P_AIR = 2 };

// What the other side knows about a unit (server: last sent, client: last received)
struct UnitState {
    unsigned serial = 0;                // server only: slots are reused
    bool alive = false;
    int  type = 0, dir = 0, hp = 0;
    int  x = 0, y = 0, nextCx = 0, nextCy = 0;
    int  order = 0, targetX = 0, targetY = 0;
    bool reverse = false;
    int  aKind = 0, aPlayer = 0, aSlot = 0, aFlags = 0;     // attack target, 1 force | 2 sticky
    int  eAction = 0, ePlayer = 0, eSlot = 0;               // advancer job
    int  posTick = 0, recvTick = 0;     // client only

    bool SameOrder(const UnitState& o) const
    {
        return order == o.order && reverse == o.reverse &&
               (!order || (targetX == o.targetX && targetY == o.targetY));
    }
    bool SameAttack(const UnitState& o) const
    {
        return aKind == o.aKind && aPlayer == o.aPlayer && aSlot == o.aSlot && aFlags == o.aFlags;
    }
    bool SameEngineer(const UnitState& o) const
    {
        return eAction == o.eAction && ePlayer == o.ePlayer && eSlot == o.eSlot;
    }
};

struct ProductionState {
    int lines, count;
    int v[5][6];                        // product, base, target, rate, upgrades, param
};
struct BuildingState {
    unsigned serial = 0;
    bool exists = false, destroyed = false;
    int  hp = 0, pending = 0, damage[3] = {};
    int  rallyX = 0, rallyY = 0;
    ProductionState prod = {};
    int  progress[5] = {}, upgrade = 0;
    int  recvTick = 0;                  // client only
};

struct PlayerState { int credits = 0, research = 0, air[5] = {}; };
struct Launch { int type, x, y, player; };

static UnitState     s_unit[MAX_PLAYERS][MAX_UNITS];
static BuildingState s_building[MAX_PLAYERS][MAX_BUILDINGS];
static PlayerState   s_player[MAX_PLAYERS];
static std::vector<Launch> s_launches;
static int  s_updates;                              // server: updates written
static int  s_now;                                  // client: game ticks
static int  s_orderTick[MAX_PLAYERS][MAX_UNITS];
static int  s_badHashes;

static const int kAirIds[5] = { 0x1E, 0x22, 0x1F, 0x21, 0x20 };

static bool IsTurret(int type) { return type >= 0x6D && type <= 0x71; }
static bool IsSentry(int type) { return type >= 25 && type <= 29; }

// ---------------------------------------------------------------------------
//  Reading the game state
// ---------------------------------------------------------------------------
static bool FindBuildingSlot(const CBuilding* b, int& player, int& slot)
{
    for (int p = 0; p < MAX_PLAYERS && b; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i)
            if (g_buildings[p][i] == b) { player = p; slot = i; return true; }
    return false;
}

static UnitState Capture(const CMobileUnit* u)
{
    UnitState s;
    if (!u || u->m_dead || u->m_netKill) return s;
    s.alive = true;
    s.serial = u->m_serial;
    s.type = u->m_type;
    s.dir = u->m_bodyDir;
    s.hp = max(1, u->m_hp);                             // 0 is sent as dead once it is
    s.x = u->m_x;  s.y = u->m_y;
    if (u->m_hasBody) {
        s.nextCx = u->m_nextCx;  s.nextCy = u->m_nextCy;
        s.order = u->m_order;
        s.reverse = u->m_order && u->m_reverse;
        s.targetX = u->m_targetX;  s.targetY = u->m_targetY;
    }
    if (u->m_attack.kind == 1 || u->m_attack.kind == 2) {
        s.aKind = u->m_attack.kind;
        s.aPlayer = u->m_attack.player;
        s.aSlot = u->m_attack.slot;
        s.aFlags = (u->m_attackForce ? 1 : 0) | (u->m_attackSticky ? 2 : 0);
    }
    if (u->m_engAction && FindBuildingSlot(u->m_engTarget, s.ePlayer, s.eSlot)) s.eAction = u->m_engAction;
    return s;
}

static BuildingState Capture(const CBuilding* b)
{
    BuildingState s;
    if (!b) return s;
    s.exists = true;
    s.serial = b->m_serial;
    s.destroyed = b->m_destroyed || b->m_netKill;
    s.hp = max(1, b->m_hp);
    s.pending = b->m_pendingHp;
    for (int i = 0; i < 3; ++i) s.damage[i] = b->m_damageBy[i];
    s.rallyX = b->m_rallyX;  s.rallyY = b->m_rallyY;
    s.prod.lines = b->m_144;
    s.prod.count = b->m_productionCount;
    for (int l = 0; l < 5; ++l) {
        int* v = s.prod.v[l];
        v[0] = b->m_productionProduct[l];  v[1] = b->m_productionBase[l];  v[2] = b->m_productionTarget[l];
        v[3] = b->m_productionRate[l];  v[4] = b->m_productionUpgrades[l];  v[5] = b->m_productionParam[l];
        s.progress[l] = b->m_productionProgress[l];
    }
    s.upgrade = b->m_upgradeProgress;
    return s;
}

static PlayerState CapturePlayer(int p)
{
    PlayerState s;
    s.credits = g_credits[p];
    s.research = g_research[p];
    for (int k = 0; k < 5; ++k) s.air[k] = g_panel[p].SpecialCount(kAirIds[k]);
    return s;
}

static void CaptureAll()
{
    for (int p = 0; p < MAX_PLAYERS; ++p) {
        for (int i = 0; i < MAX_UNITS; ++i) {
            s_unit[p][i] = Capture(i < g_unitCount[p] ? g_units[p][i] : NULL);
            s_unit[p][i].posTick = s_unit[p][i].recvTick = s_now;
        }
        for (int i = 0; i < MAX_BUILDINGS; ++i) {
            s_building[p][i] = Capture(i < g_buildingCount[p] ? g_buildings[p][i] : NULL);
            s_building[p][i].recvTick = s_now;
        }
        s_player[p] = CapturePlayer(p);
    }
}

// Which objects exist (not where): differs = a real desync
static uint32_t ExistenceHash()
{
    uint32_t h = 2166136261u;
    auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
    for (int p = 0; p < MAX_PLAYERS; ++p) {
        for (int i = 0; i < g_unitCount[p]; ++i)
            if (const CMobileUnit* u = g_units[p][i])
                if (!u->m_dead && !u->m_netKill) { mix((uint32_t)(p * MAX_UNITS + i)); mix((uint32_t)u->m_type); }
        for (int i = 0; i < g_buildingCount[p]; ++i)
            if (const CBuilding* b = g_buildings[p][i]) {
                mix((uint32_t)(p * MAX_BUILDINGS + i));
                mix((uint32_t)b->m_type * 2 + (b->m_destroyed || b->m_netKill ? 1 : 0));
            }
    }
    return h;
}

// ---------------------------------------------------------------------------
//  Server
// ---------------------------------------------------------------------------
void NetSync_ServerReset()
{
    s_launches.clear();
    s_updates = 0;
    CaptureAll();
}

void NetSync_NoteLaunch(int type, int x, int y, int player)
{
    if (g_dedicated) s_launches.push_back({ type, x, y, player });
}

static void Patch16(Writer& w, size_t at, int v)
{
    w.buf[at] = (uint8_t)v;
    w.buf[at + 1] = (uint8_t)(v >> 8);
}

static bool WriteBuilding(Writer& w, int p, int slot)
{
    const CBuilding* b = slot < g_buildingCount[p] ? g_buildings[p][slot] : NULL;
    BuildingState& old = s_building[p][slot];
    if (!b && !old.exists) return false;
    const BuildingState now = Capture(b);

    uint8_t f = 0;
    if (!now.exists) f = B_GONE;
    else {
        const bool fresh = !old.exists || old.serial != now.serial;
        if (fresh) { f |= B_NEW | B_HP | B_PRODUCTION | B_RALLY; old = BuildingState(); }
        // construction moves pending into hp on both sides: only the sum matters
        if (now.hp + now.pending != old.hp + old.pending || memcmp(now.damage, old.damage, sizeof now.damage)) f |= B_HP;
        if (memcmp(&now.prod, &old.prod, sizeof now.prod) || now.upgrade < old.upgrade) f |= B_PRODUCTION;
        for (int l = 0; l < 5; ++l)
            if (now.progress[l] < old.progress[l]) f |= B_PRODUCTION;      // a product came out
        if (now.rallyX != old.rallyX || now.rallyY != old.rallyY) f |= B_RALLY;
        if (now.destroyed && !old.destroyed) f |= B_DESTROYED;
    }
    old = now;
    if (!f) return false;

    w.U8((uint8_t)p).U16((uint16_t)slot).U8(f);
    if (f & B_NEW) w.U8((uint8_t)b->m_cx).U8((uint8_t)b->m_cy).U8((uint8_t)b->m_type);
    if (f & B_HP) {
        w.I32(now.hp).I32(now.pending);
        for (int d : now.damage) w.I32(d);
    }
    if (f & B_PRODUCTION) {
        w.U8((uint8_t)now.prod.lines).U8((uint8_t)now.prod.count).I32(now.upgrade);
        for (int l = 0; l < 5; ++l) {
            for (int v : now.prod.v[l]) w.I32(v);
            w.I32(now.progress[l]).I32(b->m_productionReady[l]).I32(b->m_productionResearch[l]);
        }
    }
    if (f & B_RALLY) w.I32(now.rallyX).I32(now.rallyY);
    return true;
}

static bool WriteUnit(Writer& w, int p, int slot)
{
    const CMobileUnit* u = slot < g_unitCount[p] ? g_units[p][slot] : NULL;
    UnitState& old = s_unit[p][slot];
    if (!u && !old.alive) return false;
    const UnitState now = Capture(u);
    if (!now.alive && !old.alive) return false;

    uint8_t f = 0;
    if (!now.alive) f = U_DEAD;
    else {
        if (!old.alive || old.serial != now.serial) { f |= U_NEW | U_HP | U_POS | U_ORDER; old = UnitState(); }
        if (now.hp != old.hp) f |= U_HP;
        if (!now.SameOrder(old)) f |= U_ORDER | U_POS;
        if (!now.SameAttack(old)) f |= U_ATTACK;
        if (!now.SameEngineer(old)) f |= U_ENGINEER;
        if ((now.x != old.x || now.y != old.y) &&
            (!now.order || (s_updates + slot) % (POS_TICKS / NetProto::UPDATE_TICKS) == 0)) f |= U_POS;
    }
    if (!f) return false;
    const int oldX = old.x, oldY = old.y;
    old = now;
    if (!(f & U_POS)) { old.x = oldX; old.y = oldY; }   // the position stays "not sent yet"

    w.U16((uint16_t)(p * MAX_UNITS + slot)).U8(f);
    if (f & U_NEW) w.U8((uint8_t)now.type).U8((uint8_t)now.dir);
    if (f & U_HP) w.I32(now.hp);
    if (f & U_POS) w.U16((uint16_t)now.x).U16((uint16_t)now.y).U8((uint8_t)now.nextCx).U8((uint8_t)now.nextCy);
    if (f & U_ORDER) w.U8((uint8_t)(now.order | (now.reverse ? 0x80 : 0))).U16((uint16_t)now.targetX).U16((uint16_t)now.targetY);
    if (f & U_ATTACK) w.U8((uint8_t)now.aKind).U8((uint8_t)now.aPlayer).U16((uint16_t)now.aSlot).U8((uint8_t)now.aFlags);
    if (f & U_ENGINEER) w.U8((uint8_t)now.eAction).U8((uint8_t)now.ePlayer).U16((uint16_t)now.eSlot);
    return true;
}

bool NetSync_WriteUpdate(Writer& w, bool withHash)
{
    ++s_updates;
    bool any = withHash;

    for (int p = 0; p < MAX_PLAYERS; ++p) {
        const PlayerState now = CapturePlayer(p);
        PlayerState& old = s_player[p];
        uint8_t f = 0;
        if (now.credits != old.credits || now.research != old.research) f |= P_MONEY;
        if (memcmp(now.air, old.air, sizeof now.air)) f |= P_AIR;
        w.U8(f);
        if (f & P_MONEY) w.I32(now.credits).I32(now.research);
        if (f & P_AIR) for (int n : now.air) w.U16((uint16_t)n);
        old = now;
        any |= f != 0;
    }

    const size_t nLaunch = min(s_launches.size(), (size_t)255);
    w.U8((uint8_t)nLaunch);
    for (size_t i = 0; i < nLaunch; ++i) {
        const Launch& l = s_launches[i];
        w.U8((uint8_t)l.type).U8((uint8_t)l.player).I32(l.x).I32(l.y);
    }
    s_launches.clear();
    any |= nLaunch > 0;

    // lists: count first, filled in afterwards
    size_t at = w.buf.size();
    int n = 0;
    w.U16(0);
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < MAX_BUILDINGS; ++i) n += WriteBuilding(w, p, i);
    Patch16(w, at, n);
    any |= n > 0;

    at = w.buf.size();
    n = 0;
    w.U16(0);
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < MAX_UNITS; ++i) n += WriteUnit(w, p, i);
    Patch16(w, at, n);
    any |= n > 0;

    w.U8(withHash ? 1 : 0);
    if (withHash) w.U32(ExistenceHash());
    return any;
}

// ---------------------------------------------------------------------------
//  Client
// ---------------------------------------------------------------------------
void NetSync_ClientReset()
{
    s_now = 0;
    s_badHashes = 0;
    for (auto& list : s_orderTick) for (int& t : list) t = -ORDER_GRACE;
    CaptureAll();
}

void NetSync_NoteOrder(int unitId)
{
    if (!g_remoteSim || unitId < 1 || unitId > MAX_PLAYERS * MAX_UNITS) return;
    s_orderTick[(unitId - 1) / MAX_UNITS][(unitId - 1) % MAX_UNITS] = s_now;
}

static void ApplyAttack(CMobileUnit* u, const UnitState& s)
{
    u->m_attack.kind = s.aKind;
    u->m_attack.player = s.aPlayer;
    u->m_attack.slot = s.aSlot;
    u->m_attackForce = (s.aFlags & 1) != 0;
    u->m_attackSticky = (s.aFlags & 2) != 0;
}

// Order and position of one unit; fresh = the state just arrived
static void Reconcile(CMobileUnit* u, const UnitState& s, bool fresh)
{
    if (!u->m_hasBody) return;
    const bool settled = s_now - s.posTick > SETTLED_TICKS;
    if (!s.order) {
        if (u->m_order) u->NetOrder(0, s.x, s.y, false);
    } else {
        const bool arrived = !u->m_order && u->m_x == s.targetX && u->m_y == s.targetY;    // a bit ahead
        if (!arrived && (u->m_order != s.order || u->m_targetX != s.targetX || u->m_targetY != s.targetY))
            u->NetOrder(s.order, s.targetX, s.targetY, s.reverse);
        if (fresh) u->m_waitTimer = 0;
    }
    if (!fresh && s.order && !settled) return;          // moving: wait for the next position
    const int dx = u->m_x - s.x, dy = u->m_y - s.y, tol = s.order ? MOVE_TOLERANCE : 0;
    if (dx * dx + dy * dy > tol * tol) u->NetPlace(s.x, s.y, s.nextCx, s.nextCy);
    if (s.order && settled) u->m_waitTimer = SETTLED_TICKS;     // blocked on the server: wait here too
}

static bool ReadUnit(Reader& r)
{
    const int id = r.U16();
    const uint8_t f = r.U8();
    const int p = id / MAX_UNITS, slot = id % MAX_UNITS;
    if (!r.ok || p >= MAX_PLAYERS) { r.ok = false; return false; }
    UnitState& s = s_unit[p][slot];
    const UnitState was = s;
    if (f & U_NEW) {
        s = UnitState();
        s.alive = true;
        s.type = r.U8();
        s.dir = r.U8();
    }
    if (f & U_HP) s.hp = r.I32();
    if (f & U_POS) {
        s.x = r.U16();  s.y = r.U16();
        s.nextCx = r.U8();  s.nextCy = r.U8();
        s.posTick = s_now;
    }
    if (f & U_ORDER) {
        const uint8_t o = r.U8();
        s.order = o & 0x7F;
        s.reverse = (o & 0x80) != 0;
        s.targetX = r.U16();  s.targetY = r.U16();
    }
    if (f & U_ATTACK) { s.aKind = r.U8(); s.aPlayer = r.U8(); s.aSlot = r.U16(); s.aFlags = r.U8(); }
    if (f & U_ENGINEER) { s.eAction = r.U8(); s.ePlayer = r.U8(); s.eSlot = r.U16(); }
    s.recvTick = s_now;
    if (!r.ok) return false;
    const int size = MAP_MAX * MAP_CELL;
    if (s.x >= size || s.y >= size || s.nextCx >= MAP_MAX || s.nextCy >= MAP_MAX || s.targetX >= size || s.targetY >= size ||
        s.aPlayer >= MAX_PLAYERS || s.aSlot >= (s.aKind == 2 ? (int)MAX_BUILDINGS : (int)MAX_UNITS) ||
        s.ePlayer >= MAX_PLAYERS || s.eSlot >= MAX_BUILDINGS) {
        r.ok = false;
        return false;
    }

    CMobileUnit* u = g_units[p][slot];
    if (f & U_DEAD) {
        s.alive = false;
        if (u && !u->m_dead) { u->m_hp = 0; u->m_netKill = true; }     // dies with its effects in Update
        return true;
    }
    if (f & U_NEW) {
        u = SpawnUnitAt(p, slot, s.type, s.x, s.y);
        if (!u) return false;
        if (u->m_hasBody) u->m_bodyDir = u->m_bodyDesiredDir = s.dir % max(1, u->m_bodyDirs);
        CBuilding* b = BuildingOnCell(u->m_cx, u->m_cy);
        if (IsTurret(s.type)) SetTurretParent(u, b);
        else if (s.type == 0x28) {
            LinkAdvancers();
            if (b && b->m_type == 100) AddGameEvent(9, s.x, s.y, p);
        } else if (s.order == 2) {                      // out of a factory
            ++g_playerStats[p][3];
            if (b && b->m_type == 0x6C) SpawnTeleportFlash(u->m_cx, u->m_cy);
        }
    }
    if (!u || u->m_dead || u->m_netKill) return false;
    if (f & U_HP) {
        if (s.hp < u->m_hp) u->m_hitTimer = 180;
        u->m_hp = s.hp;
    }
    if (f & U_ATTACK) ApplyAttack(u, s);
    if (f & U_ENGINEER) {
        CBuilding* b = g_buildings[s.ePlayer][s.eSlot];
        if (s.eAction && b) {
            if (u->m_engAction != s.eAction || u->m_engTarget != b) u->EngineerOrder(b, s.eAction, false);
        } else {
            CBuilding* done = was.eAction == CMobileUnit::ENG_REPAIR ? g_buildings[was.ePlayer][was.eSlot] : NULL;
            if (done && done == u->m_engTarget && done->m_hp >= done->m_maxHp)
                ClearEngineersOn(done, IsSentry(done->m_type) ? 0x17 : 0x18);      // "repaired"
            u->EngineerClear();
        }
    }
    if (f & (U_POS | U_ORDER)) Reconcile(u, s, true);
    return true;
}

static bool ReadBuilding(Reader& r)
{
    const int p = r.U8(), slot = r.U16();
    const uint8_t f = r.U8();
    if (!r.ok || p >= MAX_PLAYERS || slot >= MAX_BUILDINGS) { r.ok = false; return false; }
    CBuilding* b = g_buildings[p][slot];
    if ((f & (B_GONE | B_NEW)) && b) {
        RemoveBuilding(p, slot);
        InGameUI_ForgetObjects();
        PlayerInput_ForgetObjects();
        b = NULL;
    }
    if (f & B_GONE) return true;
    if (f & B_NEW) {
        const int cx = r.U8(), cy = r.U8(), type = r.U8();
        if (!r.ok || cx >= MAP_MAX || cy >= MAP_MAX) { r.ok = false; return false; }
        b = CreateBuildingAt(slot, cx, cy, p, type, false);
        RebuildBlockMap();
        if (b && !IsSentry(type) && type != 100)
            AddGameEvent(1, (b->m_cx * 2 + b->m_w) * 16, (b->m_cy * 2 + b->m_h) * 16, p);      // captured
    }
    // the fields are read even when the building is missing
    if (f & B_HP) {
        const int hp = r.I32(), pending = r.I32();
        int damage[3];
        for (int& d : damage) d = r.I32();
        BuildingState& s = s_building[p][slot];
        s.hp = hp;  s.pending = pending;  s.recvTick = s_now;
        memcpy(s.damage, damage, sizeof damage);
        if (b && r.ok && !b->m_netKill) {
            b->m_hp = hp;
            b->m_pendingHp = pending;
            memcpy(b->m_damageBy, damage, sizeof damage);
        }
    }
    if (f & B_PRODUCTION) {
        const int lines = r.U8(), count = r.U8(), upgrade = r.I32();
        int v[5][9];
        for (auto& line : v) for (int& x : line) x = r.I32();
        if (b && r.ok) {
            if (lines > b->m_144 && !(f & B_NEW))
                AddGameEvent(4, (2 * b->m_cx + b->m_w) * 16, (2 * b->m_cy + b->m_h) * 16, p);  // line added
            b->m_144 = lines;
            b->m_productionCount = count;
            b->m_upgradeProgress = upgrade;
            for (int l = 0; l < 5; ++l) {
                b->m_productionProduct[l] = v[l][0];  b->m_productionBase[l] = v[l][1];
                b->m_productionTarget[l] = v[l][2];  b->m_productionRate[l] = v[l][3];
                b->m_productionUpgrades[l] = v[l][4];  b->m_productionParam[l] = v[l][5];
                b->m_productionProgress[l] = v[l][6];  b->m_productionReady[l] = v[l][7];
                b->m_productionResearch[l] = v[l][8];
            }
        }
    }
    if (f & B_RALLY) {
        const int x = r.I32(), y = r.I32();
        if (b && r.ok) { b->m_rallyX = x; b->m_rallyY = y; }
    }
    if (f & B_NEW) s_building[p][slot].destroyed = false;
    if (f & B_DESTROYED) s_building[p][slot].destroyed = true;
    if (b && (f & B_DESTROYED)) {                       // Update runs the explosions
        b->CompleteConstruction();
        b->m_building = false;
        b->m_hp = 0;
        b->m_netKill = true;
    }
    return r.ok && b;
}

static void ReadPlayer(Reader& r, int p)
{
    const uint8_t f = r.U8();
    if (f & P_MONEY) {
        const int credits = r.I32(), research = r.I32();
        if (r.ok) SetEconomy(p, credits, research);
    }
    if (f & P_AIR)
        for (int id : kAirIds) {
            const int n = r.U16();
            if (!r.ok) return;
            while (g_panel[p].SpecialCount(id) < n) g_panel[p].AddSpecial(id);
            while (g_panel[p].SpecialCount(id) > n) g_panel[p].UseSpecial(id);
        }
}

bool NetSync_ReadUpdate(const std::vector<uint8_t>& data)
{
    Reader r(data.data(), data.size());
    bool ok = true;
    for (int p = 0; p < MAX_PLAYERS; ++p) ReadPlayer(r, p);
    for (int n = r.U8(); n > 0 && r.ok; --n) {
        const int type = r.U8(), player = r.U8(), x = r.I32(), y = r.I32();
        if (r.ok && player < MAX_PLAYERS) LaunchAircraft(type, x, y, player);
    }
    for (int n = r.U16(); n > 0 && r.ok; --n) ok &= ReadBuilding(r);
    for (int n = r.U16(); n > 0 && r.ok; --n) ok &= ReadUnit(r);
    if (r.U8() && r.ok) {                               // twice in a row: not just a moment's difference
        s_badHashes = r.U32() == ExistenceHash() ? 0 : s_badHashes + 1;
        if (s_badHashes >= 2) { s_badHashes = 0; ok = false; }
    }
    return ok && r.ok;
}

void NetSync_ClientStep()
{
    if (g_paused) return;
    for (int t = 0; t < g_ticks; ++t) {
        ++s_now;
        // every unit is looked at twice a second, without any traffic
        for (int p = 0; p < MAX_PLAYERS; ++p)
            for (int i = s_now % POS_TICKS; i < g_unitCount[p]; i += POS_TICKS) {
                CMobileUnit* u = g_units[p][i];
                const UnitState& s = s_unit[p][i];
                if (!u || u->m_dead || u->m_netKill || !s.alive) continue;
                if (s_now - s_orderTick[p][i] < ORDER_GRACE || s_now - s.recvTick < POS_TICKS / 2) continue;
                u->m_hp = s.hp;
                if (u->m_attack.kind != s.aKind || u->m_attack.player != s.aPlayer || u->m_attack.slot != s.aSlot)
                    ApplyAttack(u, s);
                Reconcile(u, s, false);
            }
        // hits only this client saw are undone
        for (int p = 0; p < MAX_PLAYERS; ++p)
            for (int i = s_now % POS_TICKS; i < g_buildingCount[p]; i += POS_TICKS) {
                CBuilding* b = g_buildings[p][i];
                const BuildingState& s = s_building[p][i];
                if (!b || s.destroyed || s_now - s.recvTick < POS_TICKS) continue;
                b->m_hp = s.hp + s.pending - b->m_pendingHp;
                memcpy(b->m_damageBy, s.damage, sizeof s.damage);
            }
    }
}
