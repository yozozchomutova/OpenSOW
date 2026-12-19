// NetGame.cpp - see NetGame.h
#include "NetGame.h"
#include "NetSync.h"
#include "Net.h"
#include "SowGlobals.h"
#include "GameFrame.h"
#include "Building.h"
#include "PlayerInput.h"
#include "InGameUI.h"
#include "Sprites.h"
#include "Surface.h"
#include "Font.h"
#include "TextUi.h"
#include "LevelMap.h"
#include "SaveGame.h"
#include "SaveArchive.h"
#include "stb/stb_image.h"
#include <algorithm>
#include <cstring>

// stb_image_write (ThirdParty.c) has no header prototype for it
extern "C" unsigned char* stbi_zlib_compress(unsigned char* data, int data_len, int* out_len, int quality);

using NetProto::Order;

// Order types above the unit commands (CMobileUnit::CMD_*): player actions
enum { ORD_SENTRY = 100,        // unit = sentry type, x / y = cell
       ORD_AIRSTRIKE,           // unit = air strike type, x / y = pixels
       ORD_RALLY,               // target = the factory, x / y = pixels
       ORD_PAUSE,               // unit = 1 pause, 0 resume
       ORD_UPGRADE,             // target = the building, x = production line
       ORD_STEPBACK };          // unit = unit id

static const int kCursorTicks = 4;                  // cursor send interval (15 Hz)
static std::vector<Order> s_pending;                // local orders of this frame
static int s_cursorTimer;
static int s_lastCursorX = -1, s_lastCursorY = -1;
static bool s_synced;                               // the first snapshot was loaded
static int  s_resyncTimer;                          // ticks until a snapshot may be asked for again
static const int kResyncWait = 5 * 60;

struct ShownCursor { uint32_t memberId; int x, y; };
static std::vector<ShownCursor> s_shown;            // smoothed positions

bool NetGame_Active() { return Net::InGame(); }

void NetGame_Begin()
{
    Net::SetInGame(true);
    const int team = Net::MyTeam();
    if (team != 0) g_settings[team] = g_settings[0];    // settings follow the local player index
    g_curProfile = team;
    s_pending.clear();
    s_shown.clear();
    s_lastCursorX = s_lastCursorY = -1;
    g_remoteSim = false;                            // on once the level is loaded (NetGame_Update)
    s_synced = false;
    s_resyncTimer = 0;
}

void NetGame_End()
{
    if (Net::GetState() != Net::OFFLINE) Net::Disconnect();
    g_curProfile = 0;
    g_remoteSim = false;
    s_pending.clear();
    s_shown.clear();
}

static bool s_serverAi[MAX_PLAYERS];

bool NetGame_AiControls(int player)
{
    if (g_dedicated) return (unsigned)player < MAX_PLAYERS && s_serverAi[player];
    return !NetGame_Active();                       // clients get the computer player's moves from the server
}

void NetGame_SetServerAi(int player, bool on)
{
    if ((unsigned)player < MAX_PLAYERS) s_serverAi[player] = on;
}

void SubmitOrder(CMobileUnit* u, const CMobileUnit::Command& c, bool queue)
{
    if (!u) return;
    if (!NetGame_Active()) { u->IssueCommand(c, queue); return; }
    Order o;
    o.unit = (uint32_t)u->m_id;
    o.type = (uint8_t)c.type;
    o.flags = (queue ? NetProto::ORD_QUEUE : 0) | (c.force ? NetProto::ORD_FORCE : 0);
    o.x = c.x;
    o.y = c.y;
    o.tKind = (uint8_t)c.target.kind;
    o.tPlayer = (uint8_t)c.target.player;
    o.tSlot = (uint16_t)c.target.slot;
    s_pending.push_back(o);
}

Order NetGame_PauseOrder(bool on)
{
    Order o;
    o.unit = on ? 1 : 0;
    o.type = ORD_PAUSE;
    return o;
}

static void QueueAction(int type, uint32_t arg, int x, int y)
{
    Order o;
    o.unit = arg;
    o.type = (uint8_t)type;
    o.x = x;
    o.y = y;
    s_pending.push_back(o);
}

bool SubmitSentry(int player, int type, int cx, int cy)
{
    if (!NetGame_Active()) return PlaceSentry(player, type, cx, cy);
    QueueAction(ORD_SENTRY, (uint32_t)type, cx, cy);
    return true;
}

bool SubmitAirStrike(int player, int type, int x, int y)
{
    if (!NetGame_Active()) return OrderAirStrike(player, type, x, y);
    if (g_panel[player].SpecialCount(type) <= 0) return false;
    QueueAction(ORD_AIRSTRIKE, (uint32_t)type, x, y);
    return true;
}

// Queues an action on an own building; false if it is gone
static bool QueueBuildingAction(int type, int player, CBuilding* b, int x, int y)
{
    for (int p = 0; p < MAX_PLAYERS && b; ++p)          // the pointer may be gone: find it first
        for (int i = 0; i < g_buildingCount[p]; ++i)
            if (g_buildings[p][i] == b) {
                if (b->m_destroyed || b->m_player != player) return false;
                QueueAction(type, 0, x, y);
                Order& o = s_pending.back();
                o.tKind = 2;
                o.tPlayer = (uint8_t)p;
                o.tSlot = (uint16_t)i;
                return true;
            }
    return false;
}

bool SubmitRally(int player, CBuilding* b, int x, int y)
{
    if (!NetGame_Active()) return SetRallyPoint(player, b, x, y);
    return QueueBuildingAction(ORD_RALLY, player, b, x, y);
}

bool SubmitUpgrade(int player, CBuilding* b, int slot)
{
    if (!NetGame_Active()) return b->UpgradeProduction(slot);
    if ((unsigned)slot >= 5 || g_research[player] < b->m_productionResearch[slot] ||
        b->m_productionUpgrades[slot] >= b->m_productionParam[slot]) return false;
    return QueueBuildingAction(ORD_UPGRADE, player, b, slot, 0);
}

void SubmitStepBack(CMobileUnit* u)
{
    if (!NetGame_Active()) { u->StepBack(); return; }
    QueueAction(ORD_STEPBACK, (uint32_t)u->m_id, 0, 0);
}

void SubmitPause(bool on)
{
    if (!NetGame_Active()) { g_paused = on; return; }
    s_pending.push_back(NetGame_PauseOrder(on));
}

// Runs one order; skipped if it isn't allowed (any more)
void NetGame_Execute(int player, const Order& o)
{
    switch (o.type) {
    case ORD_SENTRY:    PlaceSentry(player, (int)o.unit, o.x, o.y); return;
    case ORD_AIRSTRIKE: OrderAirStrike(player, (int)o.unit, o.x, o.y); return;
    case ORD_PAUSE:     g_paused = o.unit != 0; return;
    case ORD_RALLY:
        if (o.tPlayer < MAX_PLAYERS && o.tSlot < MAX_BUILDINGS)
            SetRallyPoint(player, g_buildings[o.tPlayer][o.tSlot], o.x, o.y);
        return;
    case ORD_UPGRADE:
        if (o.tPlayer < MAX_PLAYERS && o.tSlot < MAX_BUILDINGS)
            if (CBuilding* b = g_buildings[o.tPlayer][o.tSlot])
                if (b->m_player == player) b->UpgradeProduction(o.x);
        return;
    }
    if (o.unit > (uint32_t)(MAX_PLAYERS * MAX_UNITS)) return;
    CMobileUnit* u = UnitById((int)o.unit);
    if (!u || u->m_dead || u->m_player != player) return;
    NetSync_NoteOrder(u->m_id);
    if (o.type == ORD_STEPBACK) { u->StepBack(); return; }
    CMobileUnit::Command c = {};
    c.type = o.type;
    c.x = o.x;
    c.y = o.y;
    c.force = (o.flags & NetProto::ORD_FORCE) != 0;
    c.target.kind = o.tKind;
    c.target.player = o.tPlayer;
    c.target.slot = o.tSlot;
    if (o.tPlayer >= MAX_PLAYERS) return;
    if (o.tKind == 1 && o.tSlot >= MAX_UNITS) return;
    if (o.tKind == 2) {
        if (o.tSlot >= MAX_BUILDINGS) return;
        c.bld = g_buildings[o.tPlayer][o.tSlot];    // engineer orders
    }
    u->IssueCommand(c, (o.flags & NetProto::ORD_QUEUE) != 0);
}

static void SendCursor()
{
    s_cursorTimer += g_ticks;
    if (s_cursorTimer < kCursorTicks) return;
    s_cursorTimer = 0;
    const int x = MouseWorldX(), y = MouseWorldY();
    if (x == s_lastCursorX && y == s_lastCursorY) return;
    s_lastCursorX = x;
    s_lastCursorY = y;
    Net::SendCursor(x, y);
}

// ---- snapshots ----
std::vector<uint8_t> NetGame_MakeSnapshot()
{
    SowArchive arc(true);
    SerializeGameState(arc, true);
    const uint32_t raw = (uint32_t)arc.data.size();
    int zlen = 0;
    unsigned char* z = stbi_zlib_compress(arc.data.data(), (int)raw, &zlen, 5);
    std::vector<uint8_t> out = { (uint8_t)raw, (uint8_t)(raw >> 8), (uint8_t)(raw >> 16), (uint8_t)(raw >> 24) };
    if (z) out.insert(out.end(), z, z + zlen);
    free(z);
    return out;
}

bool NetGame_LoadSnapshot(const std::vector<uint8_t>& packed)
{
    if (packed.size() < 5) return false;
    const uint32_t raw = packed[0] | (packed[1] << 8) | (packed[2] << 16) | ((uint32_t)packed[3] << 24);
    int n = 0;
    char* data = stbi_zlib_decode_malloc((const char*)packed.data() + 4, (int)packed.size() - 4, &n);
    if (!data || (uint32_t)n != raw) { free(data); return false; }

    // the local view and selection survive the reload
    const int me = (unsigned)g_curProfile < MAX_PLAYERS ? g_curProfile : 0;
    int viewX[MAX_PLAYERS], viewY[MAX_PLAYERS];
    memcpy(viewX, g_Map.m_viewX, sizeof viewX);
    memcpy(viewY, g_Map.m_viewY, sizeof viewY);
    const int scrollX = g_scrollX, scrollY = g_scrollY;
    std::vector<int> selUnits;
    std::vector<std::pair<int, int>> selBuildings;
    struct Drawn { int id, type, x, y; };
    std::vector<Drawn> drawn;
    for (int p = 0; p < MAX_PLAYERS; ++p) {
        for (int i = 0; i < g_unitCount[p]; ++i)
            if (const CMobileUnit* u = g_units[p][i]) {
                if (u->m_selected[me]) selUnits.push_back(u->m_id);
                drawn.push_back({ u->m_id, u->m_type, u->DrawX(), u->DrawY() });
            }
        for (int i = 0; i < g_buildingCount[p]; ++i)
            if (g_buildings[p][i] && g_buildings[p][i]->m_selected[me]) selBuildings.push_back({ p, i });
    }

    bool ok = true;
    try {
        SowArchive arc(data, (size_t)n);
        SerializeGameState(arc, true);
    } catch (const std::exception& e) {
        SowLog("Snapshot load failed: %s", e.what());
        ok = false;
    }
    free(data);

    memcpy(g_Map.m_viewX, viewX, sizeof viewX);
    memcpy(g_Map.m_viewY, viewY, sizeof viewY);
    g_scrollX = scrollX;
    g_scrollY = scrollY;
    for (int id : selUnits)
        if (CMobileUnit* u = UnitById(id)) u->m_selected[me] = true;
    for (const Drawn& d : drawn)                    // glide from where they were shown
        if (CMobileUnit* u = UnitById(d.id))
            if (u->m_type == d.type) u->SmoothFrom(d.x, d.y);
    for (const auto& s : selBuildings)
        if (s.second < g_buildingCount[s.first] && g_buildings[s.first][s.second])
            g_buildings[s.first][s.second]->m_selected[me] = true;
    PlayerInput_ForgetObjects();
    InGameUI_ForgetObjects();
    return ok;
}

void NetGame_Update()
{
    g_remoteSim = NetGame_Active();                 // connection lost: goes on alone
    if (!g_remoteSim) return;
    if (!s_pending.empty()) {
        Net::SendOrders(s_pending);
        s_pending.clear();
    }
    std::vector<uint8_t> snap;
    uint32_t snapTick = 0;
    bool ask = !s_synced;
    if (Net::PopSnapshot(snap, snapTick)) {
        ask = !NetGame_LoadSnapshot(snap);
        s_synced = !ask;
        NetSync_ClientReset();
        SowLog("Snapshot of server tick %u: %s", snapTick, ask ? "bad" : "loaded");
        s_resyncTimer = 0;
    }
    Net::OrderBatch b;
    while (Net::PopOrders(b)) {
        for (const Order& o : b.orders) NetGame_Execute(b.player, o);
        if (s_synced && !b.update.empty() && !NetSync_ReadUpdate(b.update)) ask = true;
    }
    if (s_synced) NetSync_ClientStep();
    s_resyncTimer -= g_ticks;
    if (ask && s_resyncTimer <= 0) {                // level just loaded, or a real desync
        SowLog(s_synced ? "Desync: asking for a snapshot" : "Asking for the game state");
        Net::RequestSnapshot();
        s_resyncTimer = kResyncWait;
    }
    SendCursor();
}

void NetGame_SendChat(const std::string& text) { Net::SendChat(text); }

bool NetGame_PopChat(int& team, std::string& text)
{
    Net::ChatLine l;
    if (!Net::PopGameChat(l)) return false;
    team = l.team;
    text = l.text;
    return true;
}

void NetGame_DrawCursors()
{
    if (!NetGame_Active()) return;
    SowSurface* bb = ScreenSurface();
    const std::vector<Net::Cursor>& list = Net::Cursors();

    // drop players who left, ease the rest toward the last received position
    s_shown.erase(std::remove_if(s_shown.begin(), s_shown.end(), [&](const ShownCursor& s) {
        return std::none_of(list.begin(), list.end(), [&](const Net::Cursor& c) { return c.memberId == s.memberId; });
    }), s_shown.end());
    for (const Net::Cursor& c : list) {
        auto it = std::find_if(s_shown.begin(), s_shown.end(), [&](const ShownCursor& s) { return s.memberId == c.memberId; });
        if (it == s_shown.end()) { s_shown.push_back({ c.memberId, c.x, c.y }); continue; }
        it->x += (c.x - it->x) / 3;
        it->y += (c.y - it->y) / 3;
    }

    for (const ShownCursor& s : s_shown) {
        const NetProto::Member* m = Net::FindMember(s.memberId);
        if (!m) continue;
        const int x = s.x - g_scrollX, y = s.y - g_scrollY;
        if (x < -20 || y < -20 || x > g_screenW + 20 || y > g_screenH + 20) continue;
        const COLORREF rgb = m->team == NetProto::TEAM_BLUE ? RGB(90, 150, 255) : RGB(90, 220, 90);
        const WORD col = SowSurface::Color(rgb);
        // arrow
        ScreenLine(x, y, x, y + 16, col, 2);
        ScreenLine(x, y, x + 11, y + 11, col, 2);
        ScreenLine(x, y + 16, x + 5, y + 11, col, 2);
        ScreenLine(x + 5, y + 11, x + 11, y + 11, col, 2);
        if (bb) {
            RECT r = { x + 14, y + 10, x + 214, y + 28 };
            Font_DrawText(bb, r, m->name.c_str(), TextUi_Font(14), rgb, DT_LEFT | DT_TOP | DT_SINGLELINE);
        }
    }
}
