// SaveGame.cpp – CGameFrame::Serialize: the game state in a savegame
// Reference: Decompiled/27_SaveLoad.cpp (section "CGameFrame::Serialize" and the
// object serializers), addresses SOW_Addresses.h namespace saveload.
//
// The stream has the original layout field for field (both real savegames parse
// to the last byte with ClaudeOutput/tools/savestream.py), so original saves load
// here and saves written here have the original structure. Each object record is
// read into a Raw* struct that mirrors the file, then turned into a port object
// (Init for the static parts, the saved fields on top); saving goes the other way.
// Fields the port doesn't keep are written with the values the original has in
// them (constants seen in real saves, Init values) or 0, see the NOT original notes.
#include "SaveGame.h"
#include "SaveArchive.h"
#include "SowGlobals.h"
#include "GameFrame.h"
#include "LevelMap.h"
#include "Briefing.h"
#include "LoadMission.h"
#include "Building.h"
#include "Unit.h"
#include "Projectile.h"
#include "Aircraft.h"
#include "InGameUI.h"
#include "ComputerPlayer.h"
#include "Sound.h"
#include "ModLoader.h"
#include <vector>
#include <algorithm>

// module parts (InGameUI.cpp, ComputerPlayer.cpp, Aircraft.cpp)
bool& RadarJammedRef();
int&  MinimapBlinkRef();
void  SerializePanel(CSaveAr& ar, int p, int& mode, int& modeTimer);
void  SerializeProfile(CSaveAr& ar, int p);
void  SerializeEventBar(CSaveAr& ar, int bar);
int&  ComputerModeRef(int p);
int&  ComputerModeTimerRef(int p);
void  SerializeComputerLists(CSaveAr& ar, int p);
int&  CarryallCargoRef();
void  ResetComputerPlayers();
extern int  g_70D718, g_70D714;                        // Script.cpp: timer minutes / seconds
extern BYTE g_70D710;                                  // Script.cpp: reinforcements came / timer ran out
extern CPlayerConfig g_PlayerCfg;

// ===========================================================================
//  ids
// ===========================================================================
static int UnitSubtype(int type)                       // switch (tables)
{
    if (type == 1 || type == 2 || type == 3 || type == 42) return 5;
    if (type == 40) return 4;
    if (type == 109 || type == 111 || type == 112 || type == 113) return 3;
    if (type == 110) return 6;
    return 1;
}
static int BuildingSubtype(int type)
{
    if (type == 25 || type == 27 || type == 28 || type == 29) return 3;
    if (type == 26) return 6;
    if (type == 101 || (type >= 104 && type <= 107)) return 7;
    return 0;
}
static int UnitIdOf(int p, int slot)
{
    if ((unsigned)p >= 3 || (unsigned)slot >= MAX_UNITS || !g_units[p][slot]) return 0;
    return MakeObjectId(1, UnitSubtype(g_units[p][slot]->m_type), p, slot);
}
static int BuildingIdOf(int p, int slot)
{
    if ((unsigned)p >= 3 || (unsigned)slot >= MAX_BUILDINGS || !g_buildings[p][slot]) return 0;
    return MakeObjectId(2, BuildingSubtype(g_buildings[p][slot]->m_type), p, slot);
}
static int BuildingIdOf(const CBuilding* b)
{
    if (!b) return 0;
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < MAX_BUILDINGS; ++i)
            if (g_buildings[p][i] == b) return BuildingIdOf(p, i);
    return 0;
}
static int PortUnitId(int id)                          // the port's unit id (Unit.cpp)
{
    if (IdKind(id) != 1 || IdOwner(id) >= 3 || IdSlot(id) >= MAX_UNITS) return 0;
    return IdOwner(id) * MAX_UNITS + IdSlot(id) + 1;
}
static int OrigUnitIdFromPort(int portId)
{
    if (portId <= 0) return 0;
    return UnitIdOf((portId - 1) / MAX_UNITS, (portId - 1) % MAX_UNITS);
}
static CBuilding* BuildingFromId(int id)
{
    if (IdKind(id) != 2 || IdOwner(id) >= 3 || IdSlot(id) >= MAX_BUILDINGS) return NULL;
    return g_buildings[IdOwner(id)][IdSlot(id)];
}
// target references: kind 1 unit, 2 building, 4 aircraft (the port keeps kind / player / slot)
static int TargetId(int kind, int player, int slot)
{
    if (kind == 1) return UnitIdOf(player, slot);
    if (kind == 2) return BuildingIdOf(player, slot);
    if (kind == 4 && (unsigned)player < 3 && (unsigned)slot < MAX_AIRCRAFT && g_aircraft[player][slot])
        return MakeObjectId(4, 0, player, slot);
    return 0;
}
static void TargetFromId(int id, int& kind, int& player, int& slot)
{
    const int k = IdKind(id);
    if (id == 0 || (k != 1 && k != 2 && k != 4)) { kind = 0; player = slot = -1; return; }
    kind = k;  player = IdOwner(id);  slot = IdSlot(id);
}

// ===========================================================================
//  raw records (field order of the file)
// ===========================================================================
// weapon (gun +0x08, advancer body +0x104): WORD 1 / 0xB377
// DWORD +08..+38, +40, +44, BYTE +04
struct RawWeapon { int f[15]; bool ready; };
static void SerWeapon(CSaveAr& ar, RawWeapon& w)
{
    ar.Tag(1, 0xB377);
    for (int& v : w.f) ar.I(v);
    ar.B(w.ready);
}
// order entry: WORD 1 / 0x1685, DWORD +08 type, +0C x, +10 y, +14, +18, BYTE +04
struct RawOrder { int f[5]; bool b; };
static void SerOrder(CSaveAr& ar, RawOrder& o)
{
    ar.Tag(1, 0x1685);
    for (int& v : o.f) ar.I(v);
    ar.B(o.b);
}
// gun part: WORD 1 / 0x393D, DWORD +50..+90, +BC, +C0, +C4, +C8, +20C, +210
// +214, +94..+B8 (10), 20 x {+CC, +D0, +D4, +D8}, weapon +08
struct RawGun { int f[34]; int seq[80]; RawWeapon w; };
static void SerGun(CSaveAr& ar, RawGun& g)
{
    ar.Tag(1, 0x393D);
    for (int& v : g.f) ar.I(v);
    for (int& v : g.seq) ar.I(v);
    SerWeapon(ar, g.w);
}
// body part: WORD 2 / 0x3462, DWORD +08..+78, +80, +F4, +F8, +FC, +100, +150
// +154, +168, +16C, +170, BYTE +7C, +14C, +158, current order +D8, queue (+CC count,
// entries +C8), path (+8C pairs from +88), pixel line (+A0 pairs from +9C), and for
// the advancer (+0C == 0x28) the engineer weapon +104
struct RawBody {
    int f[39]; bool b[3];
    RawOrder cur; std::vector<RawOrder> queue;
    std::vector<int> path, line;
    RawWeapon eng;
};
static void SerBody(CSaveAr& ar, RawBody& b)
{
    ar.Tag(2, 0x3462);
    for (int& v : b.f) ar.I(v);
    for (bool& v : b.b) ar.B(v);
    SerOrder(ar, b.cur);
    int n = (int)b.queue.size();
    ar.I(n);
    if (!ar.St()) b.queue.resize(n > 0 ? n : 0);
    for (RawOrder& o : b.queue) SerOrder(ar, o);
    for (std::vector<int>* v : { &b.path, &b.line }) {
        int k = (int)v->size() / 2;
        ar.I(k);
        if (!ar.St()) v->resize(k > 0 ? 2 * k : 0);
        for (int& x : *v) ar.I(x);
    }
    if (b.f[1] == 0x28) SerWeapon(ar, b.eng);
}
// unit: WORD 1 / 0x76BE, 29 DWORDs, 8 BYTEs, BYTE has-gun + gun, BYTE has-body + body
struct RawUnit { int f[29]; bool b[8]; bool hasGun, hasBody; RawGun gun; RawBody body; };
static void SerUnit(CSaveAr& ar, RawUnit& u)
{
    ar.Tag(1, 0x76BE);
    for (int& v : u.f) ar.I(v);
    for (bool& v : u.b) ar.B(v);
    ar.B(u.hasGun);
    if (u.hasGun) SerGun(ar, u.gun);
    ar.B(u.hasBody);
    if (u.hasBody) SerBody(ar, u.body);
}
// building: WORD 1 / 0xEBB9, 58 DWORDs, 7 BYTEs, 3 x {BYTE +88+i, DWORD
// +7C+4i}, DWORD +98[25], 5 lines (WORD 1 / 0x11B7, DWORD +04..+24)
// 8 x {+224+4i, +244+4i}, 10 x {+26C+4i, +294+4i}, DWORD +394 count, count x 5 DWORDs +2CC
struct RawBuilding {
    int a[58]; bool b[7]; bool sel[3]; int dmg[3]; int mask[25]; int line[5][9];
    int p224[8], p244[8], p26C[10], p294[10];
    std::vector<int> recs;
};
static void SerBuilding(CSaveAr& ar, RawBuilding& r)
{
    ar.Tag(1, 0xEBB9);
    for (int& v : r.a) ar.I(v);
    for (bool& v : r.b) ar.B(v);
    for (int i = 0; i < 3; ++i) { ar.B(r.sel[i]); ar.I(r.dmg[i]); }
    for (int& v : r.mask) ar.I(v);
    for (int l = 0; l < 5; ++l) {
        ar.Tag(1, 0x11B7);
        for (int& v : r.line[l]) ar.I(v);
    }
    for (int i = 0; i < 8; ++i)  { ar.I(r.p224[i]); ar.I(r.p244[i]); }
    for (int i = 0; i < 10; ++i) { ar.I(r.p26C[i]); ar.I(r.p294[i]); }
    int n = (int)r.recs.size() / 5;
    ar.I(n);
    if (!ar.St()) r.recs.resize(n > 0 ? 5 * n : 0);
    for (int& v : r.recs) ar.I(v);
}
// projectile: WORD 3 / 0x5D2A, 24 DWORDs, 15 x {+0C+4i, +48+4i, +84+4i}
// the arc (+C4, len/2), the rest of the path (+D44, from +2644 to +2648),
// +2698..+26B4, +26BC, BYTE +26B8, BYTE +26C0
struct RawProjectile {
    int a[24]; int spark[15][3]; std::vector<int> arc, path; int t[8]; int e26BC; bool b26B8, b26C0;
};
static void SerProjectile(CSaveAr& ar, RawProjectile& r)
{
    ar.Tag(3, 0x5D2A);
    for (int& v : r.a) ar.I(v);
    for (int i = 0; i < 15; ++i) for (int k = 0; k < 3; ++k) ar.I(r.spark[i][k]);
    const int idx = r.a[3], len = r.a[4];
    const int nArc = len / 2, nPath = len - idx;
    if (nArc > MAX_PATH_INTS / 2 || nPath > MAX_PATH_INTS) throw ArchiveError("Invalid archive format.");
    if (!ar.St()) { r.arc.assign(nArc > 0 ? nArc : 0, 0); r.path.assign(nPath > 0 ? nPath : 0, 0); }
    for (int& v : r.arc) ar.I(v);
    for (int& v : r.path) ar.I(v);
    for (int& v : r.t) ar.I(v);
    ar.I(r.e26BC);
    ar.B(r.b26B8);
    ar.B(r.b26C0);
}

// ===========================================================================
//  units
// ===========================================================================
static void UnitToRaw(const CMobileUnit* u, int p, int slot, RawUnit& r)
{
    memset(r.f, 0, sizeof r.f);
    int* f = r.f;
    f[0] = u->m_x;  f[1] = u->m_y;                     // +14 / +18
    f[2] = -16; f[3] = -16; f[4] = 32; f[5] = 30;      // +1C..+28 selection rectangle
    f[6] = u->m_hp;  f[7] = u->m_maxHp;  f[8] = u->m_hpBarScale;   // +30 / +34 / +38
    f[9] = 5;                                          // +50 (5 in every real save)
    f[10] = UnitIdOf(p, slot);                         // +3C
    f[11] = u->m_type;  f[13] = u->m_player;           // +40 / +44
    f[15] = -25;                                       // +64 (-25 in every real save)
    f[16] = BuildingIdOf(u->m_parent);                 // +68 the turret's sentry
    f[17] = u->m_blinkTimer;  f[18] = u->m_blinkPhase;  f[19] = u->m_blinkCount;   // +70..+78
    f[20] = TargetId(u->m_attack.kind, u->m_attack.player, u->m_attack.slot);     // +7C
    f[22] = u->m_bob;  f[23] = AIR_HEIGHT;             // +84 / +88
    f[24] = u->m_idleTimer;  f[25] = u->m_hitTimer;    // +8C / +5C
    f[27] = u->m_wreckTimer;  f[28] = u->m_wreckBlasts;   // +90 / +94
    r.b[0] = u->m_wreckBlown;  r.b[1] = u->m_dead;  r.b[2] = u->m_blinkOn;   // +98 / +2C / +6C
    r.b[3] = u->m_airborne;  r.b[4] = IsAntiAirType(u->m_type);              // +4B / +4C
    for (int i = 0; i < 3; ++i) r.b[5 + i] = u->m_selected[i];               // +48
    r.hasGun = u->m_hasGfx;
    if (r.hasGun) {
        RawGun& g = r.gun;
        memset(&g, 0, sizeof g);
        int* q = g.f;
        q[0] = u->m_gfxFramesPerSeg;  q[1] = u->m_gfxKind;  q[2] = u->m_gfxFire;   // +50..+58
        q[3] = u->m_gfxOffX;  q[4] = u->m_gfxOffY;     // +5C / +60
        q[5] = 321;  q[6] = 241;                       // +64 / +68 (constant in real saves)
        q[7] = u->m_gfxDir;  q[8] = u->m_desiredDir;   // +6C / +70
        q[9] = u->m_rotTimer;  q[10] = u->m_rotDelay;  // +74 / +78
        q[11] = TargetId(u->m_target.kind, u->m_target.player, u->m_target.slot);   // +7C
        q[12] = u->m_searchTimer;  q[13] = u->m_aimX;  q[14] = u->m_aimY;         // +80..+88
        q[15] = 0;  q[16] = 1;                         // +8C segment index, +90
        q[17] = 10;  q[18] = 10;                       // +BC / +C0
        q[19] = u->m_seqIdx;  q[20] = u->m_seqCount;   // +C4 / +C8
        q[21] = u->m_stepTimer;  q[22] = u->m_stepDelay;  q[23] = u->m_firing;   // +20C..+214
        q[24] = u->m_gfxSeg;                           // +94[+8C]
        for (int i = 0; i < 8 && i < 20; ++i) {
            g.seq[4 * i] = u->m_seq[i].seg;  g.seq[4 * i + 1] = u->m_seq[i].flash;
            g.seq[4 * i + 2] = u->m_seq[i].shot;  g.seq[4 * i + 3] = u->m_seq[i].flag;
        }
        int* w = g.w.f;
        w[0] = u->m_type;                              // gun +10
        w[2] = u->m_rangeMin;  w[3] = u->m_rangeMax;  w[4] = u->m_spread;          // +18..+20
        w[5] = u->m_reloadTimer;  w[6] = u->m_reloadBase;  w[7] = u->m_reloadSpread;   // +24..+2C
        w[8] = u->m_shots;  w[9] = u->m_projKind;  w[10] = u->m_projValue;           // +30..+38
        w[12] = u->m_gfxOffY;  w[13] = u->m_wState;  w[14] = u->m_gfxKind;          // +40 / +48 / +4C
        g.w.ready = true;                              // gun +0C
    }
    r.hasBody = u->m_hasBody;
    if (r.hasBody) {
        RawBody& b = r.body;
        memset(b.f, 0, sizeof b.f);
        memset(b.b, 0, sizeof b.b);
        int* k = b.f;                                  // k[i] = body +0x08 + 4 * i (i < 29)
        k[0] = u->m_bodyDirs;  k[1] = u->m_type;  k[3] = r.f[10];
        k[4] = u->m_bodySpeed;  k[5] = u->m_bodyKind;
        k[6] = 322;  k[7] = 242;                       // +20 / +24 (constant in real saves)
        k[9] = u->m_bodyOffY;  k[10] = u->m_bodyDir;  k[11] = u->m_bodyDesiredDir;
        k[12] = u->m_bodyRotTimer;  k[13] = u->m_bodyRotDelay;
        k[14] = u->m_hoverFrame;  k[15] = u->m_bodyAnim;  k[16] = u->m_bodyAnims;
        k[17] = u->m_bodyAnimTimer;  k[18] = u->m_bodyAnimDelay;  k[19] = u->m_hoverTimer;
        k[21] = u->m_targetX;  k[22] = u->m_targetY;   // +5C / +60
        k[23] = u->m_targetX >> 5;  k[24] = u->m_targetY >> 5;   // +64 / +68 (goal cell)
        k[25] = u->m_nextCx;  k[26] = u->m_nextCy;     // +6C / +70
        k[27] = u->m_x >> 5;  k[28] = u->m_y >> 5;     // +74 / +78
        k[29] = u->m_repathTimer;                      // +80
        k[30] = u->m_engX;  k[31] = u->m_engY;  k[32] = u->m_engAction;   // +F4..+FC
        k[33] = BuildingIdOf(u->m_engTarget);          // +100
        k[34] = u->m_engIdle;  k[35] = u->m_chaseRange;   // +150, +154
        b.b[1] = u->m_engOnSite;  b.b[2] = u->m_chaseDone;   // +14C / +158
        memset(&b.cur, 0, sizeof b.cur);
        b.cur.f[0] = u->m_order;  b.cur.f[1] = u->m_targetX;  b.cur.f[2] = u->m_targetY;
        b.cur.b = true;
        b.queue.clear();
        for (const POINT& pt : u->m_orderQueue) {
            RawOrder o = {};
            o.f[0] = 1;  o.f[1] = pt.x;  o.f[2] = pt.y;  o.b = true;
            b.queue.push_back(o);
        }
        b.path.clear();
        for (const POINT& pt : u->m_path) { b.path.push_back(pt.x); b.path.push_back(pt.y); }
        b.line.clear();
        for (const POINT& pt : u->m_line) { b.line.push_back(pt.x); b.line.push_back(pt.y); }
        memset(&b.eng, 0, sizeof b.eng);
        b.eng.f[0] = u->m_type;  b.eng.f[5] = u->m_engTimer;  b.eng.f[6] = 10;   // +120 / +124
        b.eng.f[9] = u->m_engKind;  b.eng.f[10] = 1;  b.eng.f[4] = 1;            // +130 / +134 / +11C
        b.eng.f[13] = u->m_engState;  b.eng.ready = true;                        // +144 / +108
    }
}

struct PendingLinks {                                  // resolved once the buildings are back
    std::vector<std::pair<CMobileUnit*, int>> parent, engTarget;
};

static CMobileUnit* UnitFromRaw(const RawUnit& r, int p, int slot, PendingLinks& links)
{
    const int* f = r.f;
    const int type = f[11];
    CMobileUnit* u = new CMobileUnit;
    if (!u->Init(f[0] >> 5, f[1] >> 5, p, type)) {     // static parts: sprites, weapon, speed
        delete u;
        SowLog("Load: unit %d/%d type %d can't be made", p, slot, type);
        return NULL;
    }
    u->m_id = p * MAX_UNITS + slot + 1;                // the port's id (Unit.cpp)
    u->m_x = f[0];  u->m_y = f[1];
    u->m_hp = f[6];  u->m_maxHp = f[7];  u->m_hpBarScale = f[8];
    if (f[16]) links.parent.push_back(std::make_pair(u, f[16]));
    u->m_blinkTimer = f[17];  u->m_blinkPhase = f[18];  u->m_blinkCount = f[19];
    TargetFromId(f[20], u->m_attack.kind, u->m_attack.player, u->m_attack.slot);
    u->m_attackForce = u->m_attack.kind != 0;          // the original keeps +7C only for these
    u->m_bob = ((f[22] % 42) + 42) % 42;
    u->m_idleTimer = f[24];  u->m_hitTimer = f[25];
    u->m_wreckTimer = f[27];  u->m_wreckBlasts = f[28];
    u->m_wreckBlown = r.b[0];  u->m_dead = r.b[1];  u->m_blinkOn = r.b[2];
    u->m_wreck = u->m_dead;                            // a dead unit still in the list is a burning hull
    for (int i = 0; i < 3; ++i) u->m_selected[i] = r.b[5 + i];
    if (r.hasGun && u->m_hasGfx) {
        const int* q = r.gun.f;
        u->m_gfxDir = q[7];  u->m_desiredDir = q[8];
        u->m_rotTimer = q[9];  u->m_rotDelay = q[10];
        TargetFromId(q[11], u->m_target.kind, u->m_target.player, u->m_target.slot);
        u->m_searchTimer = q[12];  u->m_aimX = q[13];  u->m_aimY = q[14];
        if ((unsigned)q[15] < 10) u->m_gfxSeg = q[24 + q[15]];
        u->m_seqIdx = q[19];
        if (u->m_seqIdx < 0 || u->m_seqIdx >= 8) u->m_seqIdx = 0;
        u->m_stepTimer = q[21];  u->m_firing = q[23] != 0;
        u->m_reloadTimer = r.gun.w.f[5];
        u->m_wState = r.gun.w.f[13];
    }
    if (r.hasBody && u->m_hasBody) {
        const RawBody& b = r.body;
        const int* k = b.f;
        u->m_bodyDir = k[10];  u->m_bodyDesiredDir = k[11];
        u->m_bodyRotTimer = k[12];  u->m_bodyRotDelay = k[13];
        u->m_hoverFrame = k[14];  u->m_bodyAnim = k[15];  u->m_bodyAnimTimer = k[17];  u->m_hoverTimer = k[19];
        u->m_targetX = k[21];  u->m_targetY = k[22];
        u->m_nextCx = k[25];  u->m_nextCy = k[26];
        u->m_repathTimer = k[29];
        u->m_engX = k[30];  u->m_engY = k[31];  u->m_engAction = k[32];
        if (k[33]) links.engTarget.push_back(std::make_pair(u, k[33]));
        u->m_engIdle = k[34];
        if (k[35] > 0) u->m_chaseRange = k[35];
        u->m_engOnSite = b.b[1];  u->m_chaseDone = b.b[2];
        u->m_order = b.cur.f[0];
        u->m_orderQueue.clear();
        for (const RawOrder& o : b.queue)
            if (o.f[0] == 1) { POINT pt = { o.f[1], o.f[2] }; u->m_orderQueue.push_back(pt); }
        u->m_path.clear();
        for (size_t i = 0; i + 1 < b.path.size(); i += 2) { POINT pt = { b.path[i], b.path[i + 1] }; u->m_path.push_back(pt); }
        u->m_line.clear();
        for (size_t i = 0; i + 1 < b.line.size(); i += 2) { POINT pt = { b.line[i], b.line[i + 1] }; u->m_line.push_back(pt); }
        if (k[1] == 0x28) {
            u->m_engTimer = b.eng.f[5];  u->m_engKind = b.eng.f[9];  u->m_engState = b.eng.f[13];
        }
    }
    u->m_cx = u->m_x >> 5;  u->m_cy = u->m_y >> 5;
    return u;
}

// ===========================================================================
//  buildings
// ===========================================================================
static void BuildingToRaw(const CBuilding* b, int p, int slot, RawBuilding& r)
{
    memset(r.a, 0, sizeof r.a);
    int* a = r.a;
    a[0] = b->m_cx;  a[1] = b->m_cy;  a[2] = b->m_cx1;  a[3] = b->m_cy1;  a[4] = b->m_w;  a[5] = b->m_h;
    a[6] = b->m_kind;
    for (int i = 0; i < 8; ++i) a[7 + i] = b->m_range[i];
    a[15] = b->m_state;  a[16] = b->m_anim;  a[17] = b->m_lastAnim;  a[18] = b->m_animTimer;  a[19] = b->m_animDelay;
    a[20] = b->m_pendingHp;  a[21] = b->m_maxHp;  a[22] = b->m_hp;  a[23] = b->m_78;
    a[24] = b->m_productionCount;  a[25] = b->m_144;  a[26] = b->m_upgradeProgress;   // +140..+148
    a[27] = b->m_player;  a[28] = BuildingIdOf(p, slot);  a[29] = b->m_type;          // +8C..+94
    a[30] = b->m_seq;  a[31] = b->m_seqCount;  a[32] = b->m_seqLeft;  a[33] = b->m_seqTimer;   // +104..+110
    for (int i = 0; i < 3; ++i) { a[35 + 2 * i] = b->m_outputX[i];  a[36 + 2 * i] = b->m_outputY[i]; }   // +124..+138
    a[43] = b->m_114;  a[44] = b->m_118;  a[45] = b->m_11C;
    a[47] = b->m_rallyX;  a[48] = b->m_rallyY;         // +2C0 / +2C4
    a[49] = b->m_hitBlinkTimer;  a[50] = b->m_hitBlinkPhase;  a[51] = b->m_hitBlinkCount;   // +150..+158
    a[52] = b->m_offX;  a[53] = b->m_offY;  a[54] = b->m_blink;  a[55] = b->m_blinkTimer;
    a[56] = OrigUnitIdFromPort(b->m_advancer);         // +FC
    r.b[0] = b->m_hitBlinkOn;  r.b[1] = b->m_animShadow;  r.b[2] = b->m_building;  r.b[3] = b->m_destroyed;
    r.b[4] = b->m_seqDone[0];  r.b[5] = b->m_seqDone[1];  r.b[6] = false;
    for (int i = 0; i < 3; ++i) { r.sel[i] = b->m_selected[i];  r.dmg[i] = b->m_damageBy[i]; }
    memcpy(r.mask, b->m_mask, sizeof r.mask);
    for (int l = 0; l < 5; ++l) {
        int* q = r.line[l];
        q[0] = b->m_productionProduct[l];  q[1] = b->m_productionBase[l];  q[2] = b->m_productionTarget[l];
        q[3] = b->m_productionProgress[l];  q[4] = b->m_productionRate[l];  q[5] = b->m_productionReady[l];
        q[6] = b->m_productionResearch[l];  q[7] = b->m_productionUpgrades[l];  q[8] = b->m_productionParam[l];
    }
    // NOT original: +224 / +244 / +26C / +294 (exit cell tables of Init) and the
    // +2CC records aren't kept by the port
    for (int i = 0; i < 8; ++i) r.p224[i] = r.p244[i] = -1;
    memset(r.p26C, 0, sizeof r.p26C);
    memset(r.p294, 0, sizeof r.p294);
    r.recs.clear();
}

static CBuilding* BuildingFromRaw(const RawBuilding& r, int p)
{
    const int* a = r.a;
    CBuilding* b = new CBuilding;
    if (!b->Init(a[0], a[1], p, a[29])) {              // layout, mask, exits, sprites
        delete b;
        SowLog("Load: building type %d at %d,%d can't be made", a[29], a[0], a[1]);
        return NULL;
    }
    b->m_state = a[15];  b->m_anim = a[16];  b->m_lastAnim = a[17];  b->m_animTimer = min(a[18], b->m_animDelay);   // delay from Init, mods can change it
    b->m_pendingHp = a[20];  b->m_maxHp = a[21];  b->m_hp = a[22];  b->m_78 = a[23];
    b->m_productionCount = a[24];  b->m_144 = a[25];  b->m_upgradeProgress = a[26];
    b->m_seq = a[30];  b->m_seqCount = a[31];  b->m_seqLeft = a[32];  b->m_seqTimer = a[33];
    for (int i = 0; i < 3; ++i) { b->m_outputX[i] = a[35 + 2 * i];  b->m_outputY[i] = a[36 + 2 * i]; }
    b->m_114 = a[43];  b->m_118 = a[44];  b->m_11C = a[45];
    b->m_rallyX = a[47];  b->m_rallyY = a[48];
    b->m_hitBlinkTimer = a[49];  b->m_hitBlinkPhase = a[50];  b->m_hitBlinkCount = a[51];
    b->m_blink = a[54];  b->m_blinkTimer = a[55];
    b->m_advancer = PortUnitId(a[56]);
    b->m_hitBlinkOn = r.b[0];  b->m_animShadow = r.b[1];  b->m_building = r.b[2];  b->m_destroyed = r.b[3];
    b->m_seqDone[0] = r.b[4];  b->m_seqDone[1] = r.b[5];
    for (int i = 0; i < 3; ++i) { b->m_selected[i] = r.sel[i];  b->m_damageBy[i] = r.dmg[i]; }
    for (int l = 0; l < 5; ++l) {
        const int* q = r.line[l];
        b->m_productionProduct[l] = q[0];  b->m_productionBase[l] = q[1];  b->m_productionTarget[l] = q[2];
        b->m_productionProgress[l] = q[3];  b->m_productionRate[l] = q[4];  b->m_productionReady[l] = q[5];
        b->m_productionResearch[l] = q[6];  b->m_productionUpgrades[l] = q[7];  b->m_productionParam[l] = q[8];
        b->m_productionClock[l] = 0;
    }
    return b;
}

// ===========================================================================
//  projectiles
// ===========================================================================
static void ProjectileToRaw(const CProjectile* q, RawProjectile& r)
{
    memset(r.a, 0, sizeof r.a);
    memset(r.spark, 0, sizeof r.spark);
    int* a = r.a;
    a[0] = q->m_x;  a[1] = q->m_y;  a[2] = q->m_height;
    a[3] = q->m_pathIdx;  a[4] = q->m_pathLen;  a[5] = q->m_trailTimer;  a[6] = q->m_trailDelay;
    a[7] = q->m_dir;  a[8] = q->m_kind;  a[9] = q->m_class;  a[10] = q->m_value;  a[11] = q->m_speed;
    a[13] = q->m_frame;  a[14] = q->m_frames;  a[15] = q->m_animTimer;  a[16] = q->m_animDelay;
    a[17] = q->m_set;
    a[19] = TargetId(q->m_targetKind, q->m_targetPlayer, q->m_targetSlot);   // +2688
    a[20] = q->m_player;  a[21] = q->m_sparkN;  a[22] = q->m_ringAcc;  a[23] = q->m_ringIdx;
    for (int i = 0; i < CProjectile::MAX_SPARKS; ++i) {
        r.spark[i][0] = q->m_sparkX[i];  r.spark[i][1] = q->m_sparkY[i];  r.spark[i][2] = q->m_sparkF[i];
    }
    const int len = (std::max)(0, (std::min)(q->m_pathLen, (int)MAX_PATH_INTS));
    const int idx = (std::max)(0, (std::min)(q->m_pathIdx, len));
    a[3] = idx;  a[4] = len;
    r.arc.assign(q->m_arc, q->m_arc + len / 2);
    r.path.assign(q->m_path + idx, q->m_path + len);
    memset(r.t, 0, sizeof r.t);
    r.t[1] = q->m_sx;  r.t[2] = q->m_sy;  r.t[3] = q->m_tx;  r.t[4] = q->m_ty;  r.t[5] = q->m_skip;
    r.e26BC = 0;  r.b26B8 = r.b26C0 = false;
}

static CProjectile* ProjectileFromRaw(const RawProjectile& r)
{
    const int* a = r.a;
    CProjectile* q = new CProjectile;
    q->Init(a[8], a[10], r.t[1], r.t[2], r.t[3], r.t[4], a[20]);   // defaults of the kind (sound is off)
    q->m_x = a[0];  q->m_y = a[1];  q->m_height = a[2];
    q->m_pathIdx = a[3];  q->m_pathLen = a[4];  q->m_trailTimer = a[5];  q->m_trailDelay = a[6];
    q->m_dir = a[7];  q->m_class = a[9];  q->m_speed = a[11];
    q->m_frame = a[13];  q->m_frames = a[14];  q->m_animTimer = a[15];  q->m_animDelay = a[16];
    q->m_set = a[17];
    TargetFromId(a[19], q->m_targetKind, q->m_targetPlayer, q->m_targetSlot);
    q->m_sparkN = a[21];  q->m_ringAcc = a[22];  q->m_ringIdx = a[23];
    for (int i = 0; i < CProjectile::MAX_SPARKS; ++i) {
        q->m_sparkX[i] = r.spark[i][0];  q->m_sparkY[i] = r.spark[i][1];  q->m_sparkF[i] = r.spark[i][2];
    }
    memset(q->m_arc, 0, sizeof q->m_arc);
    for (size_t i = 0; i < r.arc.size(); ++i) q->m_arc[i] = r.arc[i];
    memset(q->m_path, 0, sizeof q->m_path);
    for (size_t i = 0; i < r.path.size(); ++i) q->m_path[a[3] + i] = r.path[i];
    q->m_skip = r.t[5];
    q->m_stepAcc = 0;
    return q;
}

// ===========================================================================
//  aircraft (WORD 1 / 0xA2E2) and clouds (WORD 1 / 0x500C)
// ===========================================================================
static void SerAircraft(CSaveAr& ar, CAircraft* c)
{
    ar.Tag(1, 0xA2E2);
    ar.I(c->m_x);  ar.I(c->m_y);  ar.I(c->m_tx);  ar.I(c->m_ty);  ar.I(c->m_alt);       // +04..+14
    ar.I(c->m_id);  ar.I(c->m_player);  ar.I(c->m_speed);  ar.I(c->m_type);  ar.I(c->m_hp);   // +1C..+2C
    ar.I(c->m_dir);  ar.I(c->m_crashTimer);  ar.I(c->m_smokeTimer);                      // +34..+3C
    ar.I(c->m_frame);  ar.I(c->m_frames);  ar.I(c->m_animTimer);  ar.I(c->m_animDelay);  // +40..+4C
    ar.I(c->m_frameB); ar.I(c->m_framesB); ar.I(c->m_timerB); ar.I(c->m_delayB);         // +50..+5C
    ar.I(c->m_frameC); ar.I(c->m_framesC); ar.I(c->m_timerC); ar.I(c->m_delayC);         // +60..+6C
    ar.I(c->m_dropTimer);  ar.I(c->m_dropState);  ar.I(c->m_dropOffX);                   // +70..+78
    ar.I(c->m_drawX);  ar.I(c->m_drawY);                                                 // +7C / +80
    ar.I(c->m_noseX);  ar.I(c->m_payload);                                               // +18 / +88
    ar.B(c->m_drawn);  ar.B(c->m_hover);                                                 // +30 / +84
    ar.B(c->m_sndIn);  ar.B(c->m_sndOut);  ar.SkipB();  ar.SkipB();  ar.SkipB();         // +8C..+90
}

// ===========================================================================
//  the map part (same layout as the .map files, see LevelMap.h)
//  Loading keeps the level's own cell layers: the saved ones have the building
//  footprints stamped in, which the port does with Covers() instead.
//  Saving stamps them (ground and d3 = the building id, b2 = 1) like the original.
// ===========================================================================
struct MapObj { int x, y, frame, kind, id; bool anim; };

static void SerializeMap(CSaveAr& ar)
{
    CLevelMap& m = g_Map;
    std::string ver = "VER7";
    ar.S(ver);
    ar.I(m.m_viewX[0]);  ar.I(m.m_viewY[0]);           // +20 / +2C
    int w = m.m_w, h = m.m_h;
    ar.I(w);  ar.I(h);
    if (!ar.St() && (w != m.m_w || h != m.m_h)) {
        FatalError("The savegame doesn't match the level");
        throw ArchiveError("Invalid archive format.");
    }
    // footprints of the buildings, for the stored cells
    std::vector<int> stamp;
    if (ar.St()) {
        stamp.assign(MAP_MAX * MAP_MAX, 0);
        for (int p = 0; p < 3; ++p)
            for (int i = 0; i < MAX_BUILDINGS; ++i) {
                const CBuilding* b = g_buildings[p][i];
                if (!b || b->m_destroyed) continue;
                for (int x = b->m_cx; x < b->m_cx + b->m_w && x < MAP_MAX; ++x)
                    for (int y = b->m_cy; y < b->m_cy + b->m_h && y < MAP_MAX; ++y)
                        if (x >= 0 && y >= 0 && b->Covers(x, y)) stamp[x * MAP_MAX + y] = BuildingIdOf(p, i);
            }
    }
    for (int y = 0; y < h; ++y)                        // y outer, x inner, 17 bytes a cell
        for (int x = 0; x < w; ++x) {
            const int s = ar.St() ? stamp[x * MAP_MAX + y] : 0;
            WORD id = m.m_id[x][y];
            DWORD gr = s ? (DWORD)s : m.m_ground[x][y], air = m.m_air[x][y], d3 = s ? (DWORD)s : m.m_buildingAt[x][y];
            BYTE b0 = m.m_fog[x][y], b1 = m.m_noLanding[x][y], b2 = s ? 1 : m.m_noBuild[x][y];
            ar.W(id);  ar.I(gr);  ar.I(air);  ar.U8(b0);  ar.U8(b1);  ar.U8(b2);  ar.I(d3);
        }
    BYTE has = 1;
    ar.U8(has);
    if (has) {
        int n = 3;
        ar.I(n);
        for (int p = 0; p < n; ++p) {
            int dummy[6];
            const bool ok = p < 3;
            BYTE on = ok ? m.m_playerOn[p] : 0;
            int* v[6] = { ok ? &m.m_p08[p] : &dummy[0], ok ? &m.m_p14[p] : &dummy[1], ok ? &m.m_p54[p] : &dummy[2],
                          ok ? &m.m_p48[p] : &dummy[3], ok ? &m.m_p60[p] : &dummy[4], ok ? &m.m_p6C[p] : &dummy[5] };
            ar.U8(on);
            if (ok) m.m_playerOn[p] = on;
            for (int* q : v) ar.I(*q);
        }
    }
    // map objects (WORD 1 / 0xAB30, DWORD type; type 0: x, y, frame, kind, id
    // 2 BYTEs; type 1: 3 DWORDs): one draw entry per building, sorted by y
    std::vector<MapObj> objs;
    if (ar.St())
        for (int p = 0; p < 3; ++p)
            for (int i = 0; i < MAX_BUILDINGS; ++i) {
                const CBuilding* b = g_buildings[p][i];
                if (!b) continue;
                MapObj o = { b->m_cx * MAP_CELL + b->m_offX, b->m_cy * MAP_CELL + b->m_offY,
                             b->FrameStart() + b->m_anim, b->m_kind, BuildingIdOf(p, i), b->IsAnimated() };
                objs.push_back(o);
            }
    std::stable_sort(objs.begin(), objs.end(), [](const MapObj& l, const MapObj& r) { return l.y < r.y; });
    int n = (int)objs.size();
    ar.I(n);
    for (int i = 0; i < n; ++i) {
        ar.Tag(1, 0xAB30);
        int type = 0;
        ar.I(type);
        if (type == 0) {
            MapObj o = ar.St() ? objs[i] : MapObj();
            ar.I(o.x);  ar.I(o.y);  ar.I(o.frame);  ar.I(o.kind);  ar.I(o.id);
            ar.B(o.anim);  ar.SkipB();
        } else if (type == 1) {
            ar.Skip();  ar.Skip();  ar.Skip();
        } else
            throw ArchiveError("Unsupported object in the archive.");
    }
}

// ===========================================================================
// ResetGame, as far as the port has the lists
// ===========================================================================
static void ResetForLoad(bool keepTicks)
{
    FreeProjectiles();                                 // also the effects
    FreeUnits();
    FreeBuildings();
    FreeAircraft();
    FreeClouds();
    ResetComputerPlayers();
    if (!keepTicks) ResetTicks();
    for (int p = 0; p < 3; ++p) memset(g_playerStats[p], 0, sizeof g_playerStats[p]);
}

// List length in the file: the original size, longer only when the list is
static int SavedSlots(int count, int original, int limit)
{
    if (count < 0 || count > limit) throw ArchiveError("Too many objects in the archive.");
    return max(count, original);
}

// ===========================================================================
// CGameFrame::Serialize
// ===========================================================================
void SerializeGameState(SowArchive& arc, bool snapshot)
{
    CSaveAr ar(arc);
    const bool st = ar.St();
    const int schema = ar.Tag(2, 0x5A10);

    int land = g_lastLevel;
    ar.I(land);
    // custom .sowlvl path (schema 2+), empty for campaign lands
    std::string custom = (land == 0) ? g_customLevelPath : std::string();
    if (schema >= 2) ar.S(custom);
    if (!st) {
        ResetForLoad(snapshot);
        g_Sound.SetActive(false);                      // nothing heard while the lists are rebuilt
        if (!snapshot) {                               // a snapshot keeps the loaded level
            if (!custom.empty()) g_customLevelPath = custom;
            const bool ok = custom.empty() ? LoadLevel(land, "") : LoadCustomLevel(custom);
            if (!ok) {                                 // script settings, map, gfx
                g_Sound.SetActive(true);
                throw ArchiveError("Archive error.");
            }
            g_curLand = land;                          // NOT original: isn't saved
        }
    }
    if (snapshot) {                                    // NOT original: the game clock
        ar.I(g_tickPhase);  ar.I(g_clockSec);  ar.I(g_clockTick);  ar.I(g_clockTotal);
        ar.B(g_paused);
    }

    ar.Skip(0);                                        // random table index (the port uses rand())
    ar.Skip(1);                                        // (set by ResetGame only)
    ar.SkipB(false);                                   // g_49FBAC (the state's first frame)
    ar.B(RadarJammedRef());                            // (stored as a DWORD)
    ar.I(MinimapBlinkRef());
    ar.I(g_70D718);                                    // timer minutes
    ar.I(g_70D714);                                    // timer seconds
    {
        bool v = g_70D710 == 1;  ar.B(v);  g_70D710 = v ? 1 : 0;
    }
    ar.I(CarryallCargoRef());
    for (int p = 0; p < 3; ++p) {
        ar.I(g_credits[p]);
        ar.I(g_research[p]);
        ar.I(g_power[p]);
        // id generation counters [1000] / [300] / [500]
        // [30]: the port's ids have none, written as 0
        for (int n : { 1000, 300, 500, 30 }) for (int i = 0; i < n; ++i) { BYTE z = 0; ar.U8(z); }
    }
    for (int p = 0; p < 3; ++p) SerializeComputerLists(ar, p);

    SerializeMap(ar);
    for (int p = 0; p < 3; ++p)
        SerializePanel(ar, p, ComputerModeRef(p), ComputerModeTimerRef(p));
    if (!snapshot)                                     // local UI: groups, bookmarks
        for (int p = 0; p < 3; ++p) SerializeProfile(ar, p);
    for (int p = 0; p < 3; ++p) {
        ar.Tag(1, 0x18C7);
        for (int i = 1; i <= 31; ++i) ar.I(g_playerStats[p][i]);   // +04..+7C
    }
    // the campaign progress (317 bytes): storing writes campaignSave.cfg as it is
    // now; loading merges it into campaignSave.cfg (done wins, then available)
    if (!snapshot) {
        BYTE buf[CPlayerConfig::FILE_SIZE];
        if (st) {
            g_PlayerCfg.Load();
            g_PlayerCfg.Serialize(buf, true);
            arc.Write(buf, sizeof buf);
        } else {
            if (arc.Read(buf, sizeof buf) != sizeof buf) throw ArchiveError("Unexpected end of file.");
            CPlayerConfig saved;
            if (!saved.Serialize(buf, false)) throw ArchiveError("Unexpected object in the archive.");
            g_PlayerCfg.Load();
            for (int i = 0; i < CPlayerConfig::MAX_LANDS; ++i) {
                BYTE& d = g_PlayerCfg.m_land[i];
                const BYTE s = saved.m_land[i];
                d = (d == LAND_DONE || s == LAND_DONE) ? LAND_DONE
                  : (d == LAND_AVAILABLE || s == LAND_AVAILABLE) ? LAND_AVAILABLE : LAND_LOCKED;
            }
            g_PlayerCfg.Save();
        }
    }
    ar.Marker("P2v3", ". (panel2 loading)");
    if (!snapshot) SerializeEventBar(ar, 0);           // players 0.. (0: single game)
    ar.Marker("aS2n", ". (asituation loading)");
    for (int i = 0; i < 128 * 128; ++i) { bool z = false; ar.B(z); }   // crater cells (craters not in the port)

    // units
    PendingLinks links;
    for (int p = 0; p < 3; ++p) {
        int count = g_unitCount[p];
        ar.I(count);
        if (!st) g_unitCount[p] = 0;
        const int slots = SavedSlots(count, 1000, MAX_UNITS);
        for (int i = 0; i < slots; ++i) {
            bool has = st && g_units[p][i];
            ar.B(has);
            if (!has) continue;
            RawUnit r;
            if (st) UnitToRaw(g_units[p][i], p, i, r);
            SerUnit(ar, r);
            if (!st) {
                g_units[p][i] = UnitFromRaw(r, p, i, links);
                if (g_units[p][i] && i >= g_unitCount[p]) g_unitCount[p] = i + 1;
            }
        }
        if (!st && count > g_unitCount[p] && count <= MAX_UNITS) g_unitCount[p] = count;
    }
    ar.Marker("Ua63", ". (unit loading)");

    // buildings
    for (int p = 0; p < 3; ++p) {
        int count = g_buildingCount[p];
        ar.I(count);
        if (!st) g_buildingCount[p] = 0;
        const int slots = SavedSlots(count, 300, MAX_BUILDINGS);
        for (int i = 0; i < slots; ++i) {
            bool has = st && g_buildings[p][i];
            ar.B(has);
            if (!has) continue;
            RawBuilding r;
            if (st) BuildingToRaw(g_buildings[p][i], p, i, r);
            SerBuilding(ar, r);
            if (!st) {
                g_buildings[p][i] = BuildingFromRaw(r, p);
                if (g_buildings[p][i] && i >= g_buildingCount[p]) g_buildingCount[p] = i + 1;
            }
        }
        if (!st && count > g_buildingCount[p] && count <= MAX_BUILDINGS) g_buildingCount[p] = count;
    }
    ar.Marker("B17u", ". (building loading)");
    if (!st) {                                         // the links into the building list
        for (auto& l : links.parent) SetTurretParent(l.first, BuildingFromId(l.second));
        for (auto& l : links.engTarget) l.first->m_engTarget = BuildingFromId(l.second);
    }

    // projectiles
    for (int p = 0; p < 3; ++p) {
        int count = g_projectileCount[p];
        ar.I(count);
        if (!st) g_projectileCount[p] = 0;
        for (int i = 0; i < MAX_PROJECTILES; ++i) {
            bool has = st && g_projectiles[p][i];
            ar.B(has);
            if (!has) continue;
            RawProjectile r;
            if (st) ProjectileToRaw(g_projectiles[p][i], r);
            SerProjectile(ar, r);
            if (!st) {
                g_projectiles[p][i] = ProjectileFromRaw(r);
                if (i >= g_projectileCount[p]) g_projectileCount[p] = i + 1;
            }
        }
    }
    // aircraft
    for (int p = 0; p < 3; ++p) {
        int count = g_aircraftCount[p];
        ar.I(count);
        if (!st) g_aircraftCount[p] = 0;
        for (int i = 0; i < MAX_AIRCRAFT; ++i) {
            bool has = st && g_aircraft[p][i];
            ar.B(has);
            if (!has) continue;
            CAircraft* c = st ? g_aircraft[p][i] : new CAircraft;
            SerAircraft(ar, c);
            if (!st) {
                g_aircraft[p][i] = c;
                if (i >= g_aircraftCount[p]) g_aircraftCount[p] = i + 1;
            }
        }
    }
    // craters (WORD 1 / 0x57A9, 4 DWORDs): not in the port
    {
        int n = 0;
        ar.I(n);
        for (int i = 0; i < n; ++i) { ar.Tag(1, 0x57A9); for (int k = 0; k < 4; ++k) ar.Skip(); }
    }
    // clouds
    {
        int n = (int)g_clouds.size();
        ar.I(n);
        for (int i = 0; i < n; ++i) {
            CCloud* c = st ? g_clouds[i] : new CCloud;
            ar.Tag(1, 0x500C);
            ar.I(c->m_x);  ar.I(c->m_y);  ar.I(c->m_speed);
            if (!st) g_clouds.push_back(c);
        }
    }
    ar.Marker("Checksum", "");

    if (!st) {
        g_Map.m_dirty = 2;
        g_Map.BuildGrids();
        RebuildUnitGrids();
        if (!snapshot) {                               // a snapshot keeps the clouds and camera
            SetCloudLevel(g_settings[(unsigned)g_curProfile < 3 ? g_curProfile : 0].clouds);
            const int me = (unsigned)g_curProfile < 3 ? g_curProfile : 0;
            g_Map.ScrollTo(g_Map.m_viewX[me], g_Map.m_viewY[me], me);
        }
        g_Sound.SetActive(true);
        if (!snapshot) Mods_PostLevelLoad();
    }
}
