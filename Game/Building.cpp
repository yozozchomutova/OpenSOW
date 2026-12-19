// Building.cpp – buildings and sentries, see Building.h
// Init GetBuildingStats
// footprint CompleteConstruction
// Update DrawAnimated map object draw
// CreateUnit GetUnit
#include "Building.h"
#include "SowGlobals.h"
#include "LevelMap.h"
#include "LoadingScreen.h"
#include "Unit.h"
#include "Projectile.h"
#include "InGameUI.h"
#include "Sound.h"
#include "CoreInit.h"
#include "LoadMission.h"
#include "SpritePack.h"

CBuilding* g_buildings[MAX_PLAYERS][MAX_BUILDINGS];
int        g_buildingCount[MAX_PLAYERS];

// ---------------------------------------------------------------------------
//  Per-type layout. Init switches on type - 0x19; footprint and hit points
//  come from tables. Every unknown type is an error box in the original.
// ---------------------------------------------------------------------------
struct BuildingDef
{
    int type, kind, w, h, offX, offY;
    int range[8];
    int animDelay;
    bool animShadow;
    int maxHp, v78;
};
static BuildingDef kDefs[] = {
//    type kind w  h  offX  offY   frame ranges per state            delay shadow  maxHp  +0x78
    {  25,  9, 1, 1, 0x10, 0x16, { 0, 1, 2, 3, 4, 5, 5, 6 },          6, false,   900, 0x48 },  // sentry01
    {  26, 10, 1, 1, 0x10, 0x14, { 0, 1, 2, 3, 4, 5, 5, 6 },          6, false,  1250, 0x48 },  // sentry02
    {  27, 10, 1, 1, 0x10, 0x14, { 0, 1, 2, 3, 4, 5, 5, 6 },          6, false,  1540, 0x48 },
    {  28, 11, 1, 2, 0x10, 0x35, { 0, 1, 2, 3, 4, 5, 5, 6 },          6, false,  2100, 0x48 },  // sentry03
    {  29, 11, 1, 2, 0x10, 0x35, { 0, 1, 2, 3, 4, 5, 5, 6 },          6, false,  2600, 0x48 },
    { 100,  0, 4, 4, 0x40, 0x30, { 0, 1, 2, 3, 4, 5, 6, 7 },       6000, false, 13536, 0x90 },  // HQ
    { 101,  1, 3, 3, 0x30, 0x30, { 0, 1, 2, 3, 15, 16, 17, 18 },      2, false, 13536, 0x90 },  // light factory
    { 102,  2, 5, 4, 0x4F, 0x2C, { 0, 1, 2, 3, 15, 16, 17, 18 },      2, false, 13536, 0x90 },  // medium factory
    { 103,  3, 5, 4, 0x50, 0x30, { 0, 1, 2, 3, 15, 16, 17, 18 },      2, false, 13536, 0x90 },  // heavy factory
    { 104,  5, 3, 4, 0x30, 0x33, { 0, 1, 2, 3, 25, 26, 27, 28 },      6, true,  13536, 0x90 },  // air factory
    { 105,  6, 3, 3, 0x30, 0x25, { 0, 1, 2, 3, 15, 16, 17, 18 },      6, false, 13536, 0x90 },  // mine
    { 106,  7, 3, 3, 0x30, 0x27, { 0, 1, 2, 3, 15, 16, 17, 18 },      4, false, 13536, 0x90 },  // research lab
    { 107,  8, 3, 4, 0x30, 0x39, { 0, 1, 2, 3, 15, 16, 17, 18 },      2, false, 13536, 0x90 },  // wind power
    { 108,  4, 4, 3, 0x40, 0x2B, { 0, 1, 2, 3, 11, 12, 13, 14 },      4, false, 13536, 0x90 },  // walker factory
};

static BuildingDef* FindDef(int type)
{
    for (BuildingDef& d : kDefs)
        if (d.type == type) return &d;
    return NULL;
}

bool SetBuildingAnimDelay(int type, int ticks)
{
    BuildingDef* d = FindDef(type);
    if (!d || ticks < 1) return false;
    d->animDelay = ticks;
    return true;
}

// ---------------------------------------------------------------------------
// footprint(type, &idx, &w, &h) (bytes, jumps) and
// the masks + idx * 100 (25 dwords, row = y). The mask is copied to
// +0x98 and stamps the cells with 1 into the grids
// (map object id) and (byte 1); clears them.
// ---------------------------------------------------------------------------
static const char* FootprintMask(int type)
{
    switch (type) {
    case 25: case 26: case 27:  return "1";                       // idx 8 / 9   1 x 1
    case 28: case 29:           return "11";                      // idx 10      1 x 2
    case 100:                   return "0000111111111111";        // idx 0       4 x 4
    case 101:                   return "000111110";               // idx 1       3 x 3
    case 102: case 103:         return "00000111111111111110";    // idx 2 / 3   5 x 4
    case 104: case 107:         return "000111111111";            // idx 4 / 7   3 x 4
    case 105:                   return "000111111";               // idx 5       3 x 3
    case 106:                   return "111111111";               // idx 6       3 x 3
    case 108:                   return "111111111111";            // idx 11      4 x 3
    }
    return "";
}

bool CBuilding::Covers(int x, int y) const
{
    const int dx = x - m_cx, dy = y - m_cy;
    if (dx < 0 || dy < 0 || dx >= m_w || dy >= m_h) return false;
    return m_mask[dy * m_w + dx] == 1;
}

// ===========================================================================
// ===========================================================================
// GetBuildingStats: the hit points of a building type (0 unknown)
int BuildingTypeMaxHp(int type) { const BuildingDef* d = FindDef(type); return d ? d->maxHp : 0; }

const char* BuildingFootprint(int type, int* w, int* h)
{
    const BuildingDef* d = FindDef(type);
    if (!d) return nullptr;
    if (w) *w = d->w;
    if (h) *h = d->h;
    return FootprintMask(type);
}

SowFrame BuildingPreviewSprite(int type, int player, int* offX, int* offY)
{
    const BuildingDef* d = FindDef(type);
    if (!d || d->kind < 0 || d->kind >= BUILD_KINDS) return nullptr;
    // state 3 = working; neutral: state 6, the last (white) frame of the blue set
    const int f = player == 2 ? d->range[6] : d->range[3];
    if (f < 0 || f >= 30) return nullptr;
    *offX = d->offX;
    *offY = d->offY;
    return (player == 1 ? g_buildGreen : g_buildBlue)[d->kind][f];
}

int SentryTurretType(int type, int* dy)
{
    *dy = (type == 28 || type == 29) ? 1 : 0;
    switch (type) {
    case 25: return 0x6D;
    case 26: return 0x6E;
    case 27: return 0x6F;
    case 28: return 0x70;
    case 29: return 0x71;
    }
    return 0;
}

CBuilding::CBuilding()
{
    memset(&m_cx, 0, (BYTE*)(&m_144 + 1) - (BYTE*)&m_cx);
    memset(m_productionProduct, 0, sizeof m_productionProduct);
    m_upgradeProgress = 0;
    memset(m_productionParam, 0, sizeof m_productionParam);
    memset(m_productionTarget, 0, sizeof m_productionTarget);
    memset(m_productionProgress, 0, sizeof m_productionProgress);
    memset(m_productionRate, 0, sizeof m_productionRate);
    memset(m_productionResearch, 0, sizeof m_productionResearch);
    memset(m_productionUpgrades, 0, sizeof m_productionUpgrades);
    memset(m_productionClock, 0, sizeof m_productionClock);
    memset(m_productionReady, 0, sizeof m_productionReady);
    m_productionCount = 0;
    m_state = -1;
    m_hitBlinkOn = false;
    m_hitBlinkTimer = m_hitBlinkPhase = m_hitBlinkCount = 0;
}

void CBuilding::StartBlink()
{
    m_hitBlinkOn = true;
    m_hitBlinkPhase = 1;
    m_hitBlinkTimer = 5;
    m_hitBlinkCount = 8;
    if ((unsigned)m_player < MAX_PLAYERS)
        for (int i = 0; i < g_unitCount[m_player]; ++i)
            if (CMobileUnit* u = g_units[m_player][i])
                if (u->m_parent == this) u->StartBlink();
}

// ===========================================================================
// Init(cx, cy, player, type)
//  Footprint mask (+0x98), exits A / B / C for
//  101 (A 1,1 B 3,3) and 102 / 103 / 108 (A 2,1 B 4,3 C 1,0), +0x108 = 5 (2 for 25).
//  Not reconstructed: the map object registration (drawn by
//  DrawBuildings instead), the grid stamp (Covers() and the block map
//  stand in) and the fog reveal around own buildings.
// ===========================================================================
bool CBuilding::Init(int cx, int cy, int player, int type)
{
    const BuildingDef* d = FindDef(type);
    if (!d) {
        SowLog("CreateUnit: unknown building type %d", type);   // error box
        return false;
    }
    m_cx = cx;  m_cy = cy;                             // +0x04 / +0x08
    m_player = player;                                 // +0x8C
    m_type = type;                                     // +0x94
    m_building = true;                                 // +0x68
    m_destroyed = false;                               // +0x69
    memset(m_selected, 0, sizeof m_selected);           // +0x88..+0x8A
    m_blink = m_blinkTimer = 0;                        // +0x60 / +0x64
    m_state = -1;  m_lastAnim = -1;                    // +0x48 / +0x50
    m_anim = 0;                                        // +0x4C
    m_kind = d->kind;                                  // +0x24
    m_offX = d->offX;  m_offY = d->offY;               // +0x1C / +0x20
    memcpy(m_range, d->range, sizeof m_range);         // +0x28 .. +0x44
    m_animTimer = m_animDelay = d->animDelay;          // +0x54 / +0x58
    m_animShadow = d->animShadow;                      // +0x5C
    m_maxHp = d->maxHp;  m_78 = d->v78;                // +0x70 / +0x78
    m_w = d->w;  m_h = d->h;                           // +0x14 / +0x18
    m_cx1 = cx + m_w;  m_cy1 = cy + m_h;               // +0x0C / +0x10
    m_pendingHp = m_maxHp;                             // +0x6C = +0x70
    m_hp = 1;                                          // +0x74
    // Init defaults the spawn and move-to cells to -1. Factory type
    // cases replace these with footprint-relative coordinates consumed
    // when a unit leaves the building.
    m_outputX[0] = m_outputY[0] = -1;
    m_outputX[1] = m_outputY[1] = -1;
    m_outputX[2] = m_outputY[2] = -1;
    {
        const char* mask = FootprintMask(type);        // +0x98
        for (int i = 0; i < 25; ++i)
            m_mask[i] = (i < (int)strlen(mask) && mask[i] == '1') ? 1 : 0;
    }
    memset(m_damageBy, 0, sizeof m_damageBy);         // +0x7C
    m_seq = 0;  m_seqDone[0] = m_seqDone[1] = false;   // +0x104, +0x100 / +0x101
    m_seqCount = (type >= 25 && type <= 29) ? 2 : 5;   // +0x108; sentries: 1 explosion (was 4 for 26-29)
    m_seqLeft = 0;  m_seqTimer = 0;
    memset(m_productionBase, 0, sizeof m_productionBase);
    m_rallyX = m_rallyY = -1;                          // +0x2C0 / +0x2C4 (set by the rally-point button)
    switch (type) {
    case 101:
        m_outputX[0] = 1; m_outputY[0] = 1;
        m_outputX[1] = 3; m_outputY[1] = 3;
        break;
    case 102: case 103: case 108:
        m_outputX[0] = 2; m_outputY[0] = 1;
        m_outputX[1] = 4; m_outputY[1] = 3;
        m_outputX[2] = 1; m_outputY[2] = 0;
        break;
    }
    return true;
}

// ===========================================================================
// ===========================================================================
void CBuilding::CompleteConstruction()
{
    m_hp += m_pendingHp;
    m_pendingHp = 0;
}

// ===========================================================================
// SetupProduction(r2..r11)
//  The EDT record supplies five product IDs followed by five per-product
//  parameters. The original creates five 0x28-byte queue records, initializes
//  each product through, and counts the nonzero product IDs in +0x140.
//  Keep those values on the building so its factory panel and tick can consume
//  the actual mission configuration rather than inventing a factory roster.
// ===========================================================================
// record Init(product): rate +0x14 = 30, progress and the ready
// flag 0; the work target +0x0C (stored doubled) and the research price +0x1C
// by product. Other products are an error box.
static void InitProductionRecord(int code, int& target, int& rate, int& research)
{
    target = 0;
    rate = 30;
    research = 0;
    if (code == 0) return;
    if (code >= 1 && code <= 15)                                     { target = 1000; research = 500; }
    else if ((code >= 16 && code <= 24) || (code >= 41 && code <= 45)) { target = 1000; research = 200; }
    else if ((code >= 30 && code <= 32) || code == 46)               { target = 2000; research = 200; }
    else if (code == 33 || code == 34)                                { target = 2000; research = 200; }
    else SowLog("Unknown product %d", code);
    target *= 2;
}

void CBuilding::SetupProduction(const int* values)
{
    m_productionCount = 0;
    for (int i = 0; i < 5; ++i) {
        m_productionProduct[i] = values ? values[i] : 0;
        m_productionBase[i] = m_productionProduct[i];   // +0x164 + i * 0x28
        m_productionParam[i] = values ? values[i + 5] : 0;
        m_productionProgress[i] = 0;
        m_productionUpgrades[i] = 0;
        m_productionReady[i] = 0;
        m_productionClock[i] = 0;
        InitProductionRecord(m_productionProduct[i], m_productionTarget[i],
                             m_productionRate[i], m_productionResearch[i]);
        if (m_productionProduct[i] != 0) ++m_productionCount;
    }
}

int BuildingEntranceY(const CBuilding* b)
{
    if (b->m_type == 0x1C || b->m_type == 0x1D || b->m_type == 0x6C) return b->m_cy + 1;
    const int mid = b->m_w >> 1;
    for (int row = 0; row < b->m_h; ++row) {
        const int k = row * b->m_w + mid;
        if (k < 25 && b->m_mask[k] == 1) return b->m_cy + row;
    }
    return b->m_cy + (b->m_h >> 1);
}

// ===========================================================================
// EngineerUpgrade: the advancer's kind 0x14 hit
// ===========================================================================
bool CBuilding::EngineerUpgrade()
{
    extern int g_70D728, g_70D72C;                     // [player] (Script.cpp)
    if (m_144 >= m_productionCount) return true;
    m_upgradeProgress += (m_player == 0) ? g_70D728 : (m_player == 1) ? g_70D72C : 0;
    const int line = m_144 < 5 ? m_144 : 4;
    if (m_upgradeProgress < m_productionTarget[line]) return false;   // +0x168 + line * 0x28
    if (g_remoteSim) { m_upgradeProgress = m_productionTarget[line]; return false; }   // the server adds the line
    ++m_144;
    m_upgradeProgress = 0;
    // on the owner's bar
    AddGameEvent(4, (2 * m_cx + m_w) * 16, (2 * m_cy + m_h) * 16, m_player);
    return true;
}

bool CBuilding::UpgradeProduction(int slot)
{
    if (slot < 0 || slot >= 5 || slot >= m_144 || m_destroyed || m_building) return false;
    if (m_player < 0 || m_player >= MAX_PLAYERS) return false;
    if (g_research[m_player] < m_productionResearch[slot]) return false;
    // product -> next level
    if (m_productionUpgrades[slot] >= m_productionParam[slot]) return false;
    int next = 0;
    switch (m_productionProduct[slot]) {
    case 1: next = 2; break;   case 2: next = 3; break;
    case 4: next = 5; break;   case 5: next = 6; break;
    case 7: next = 8; break;   case 8: next = 9; break;
    case 10: next = 11; break; case 11: next = 12; break;
    case 13: next = 14; break; case 14: next = 15; break;
    case 16: next = 17; break; case 17: next = 18; break;
    case 19: next = 20; break; case 20: next = 21; break;
    case 22: next = 23; break; case 23: next = 24; break;
    }
    if (!next) return false;
    g_research[m_player] -= m_productionResearch[slot];   // paid even when refuses (NOT checked: refusal is tested first here)
    const int keep = m_productionProgress[slot];
    m_productionProduct[slot] = next;
    InitProductionRecord(next, m_productionTarget[slot], m_productionRate[slot], m_productionResearch[slot]);
    m_productionProgress[slot] = keep;
    m_productionReady[slot] = 0;
    ++m_productionUpgrades[slot];
    return true;
}

// Produce(player, tick): progress += rate-table row (rate + 12 *
// power [player]) at the tick phase ([row * 60 + tick]
// i.e. `row` work units spread over 60 ticks). Full: air-strike products
// (0x1E..0x22) go to the panel (sound 0x31 for the local player)
// and restart; the others set the ready flag. Returns the ready flag.
// The other branch (row = 3 * rate, x4 for 15..17) isn't used here.
static bool ProduceTick(CBuilding* b, int slot, int phase)
{
    const int product = b->m_productionProduct[slot];
    if (!product) return false;
    if (b->m_productionReady[slot]) return true;
    const int row = b->m_productionRate[slot] + 12 * max(0, g_power[b->m_player]);
    // the table row: `row` units over 60 ticks, evenly
    const int work = (row * (phase + 1)) / 60 - (row * phase) / 60;
    b->m_productionProgress[slot] += work;
    if (b->m_productionProgress[slot] < b->m_productionTarget[slot]) return false;
    b->m_productionProgress[slot] = b->m_productionTarget[slot];
    if (product >= 0x1E && product <= 0x22) {
        if (g_remoteSim) return false;                 // comes from the server
        g_panel[b->m_player].AddSpecial(product);
        b->m_productionProgress[slot] = 0;
        return false;
    }
    b->m_productionReady[slot] = 1;
    return true;
}

static int RandN(int n) { return n > 0 ? rand() % n : 0; }

void SpawnTeleportFlash(int cx, int cy)
{
    for (int i = 0; i < 5; ++i) {
        CEffect* e = new CEffect;                       // walker_teleport 0..0x0F, delay 3, added
        const int y = cy * MAP_CELL + RandN(0x38) - 0x0C;
        e->Init(cx * MAP_CELL + RandN(0x1E) + 1, y, 3, g_spr_walker_teleport, 0, 0x10, 1, true);
        const int skip = RandN(3);                      // the first 0..2 frames dropped
        if (skip > 0 && (int)e->m_frames.size() > skip)
            e->m_frames.erase(e->m_frames.begin(), e->m_frames.begin() + skip);
        e->m_type = 6;
        AddEffect(e);
    }
}

static bool TryReleaseProduct(CBuilding* building, int product)
{
    if (!building || product <= 0 || product > 46 || g_remoteSim) return false;   // client: units come from the server
    if (product >= 30 && product <= 34) {
        if (building->m_player < 0 || building->m_player >= MAX_PLAYERS) return false;
        g_panel[building->m_player].AddSpecial(product); // (air-factory rewards)
        return true;
    }
    // the product is the object type, for
    // the walker factory too - its .edt lines hold 41..46 (walkers and the NAB)
    const int unitType = product;
    // ReleaseUnit: A (+0x124/+0x128) is the cell the unit appears
    // on inside the footprint, B (+0x12C/+0x130) the front exit, C (+0x134/
    // +0x138) the back exit.
    //  A held by another object (position grid, id kind 1): wait.
    //  B free: the unit is made on A, drives straight to B
    //    (SetOrder(2), no path) and then on to two cells below B (AddOrder(1)).
    //  - else C free: the same through C and on to two cells above C.
    //  - neither: wait (false; the line stays ready).
    // Each release counts +0x0C [player]. A rally point (+0x2C0
    // +0x2C4, pixels, inside the map) is appended as a third order. The walker
    // factory (0x6C) first spawns 5 walker_teleport effects at A.
    if (building->m_outputX[0] < 0 || building->m_outputY[0] < 0) return false;
    const int ax = building->m_cx + building->m_outputX[0];
    const int ay = building->m_cy + building->m_outputY[0];
    if ((unsigned)ax >= (unsigned)g_mapW || (unsigned)ay >= (unsigned)g_mapH) return false;
    if (g_gridGround1[ax * MAP_MAX + ay] != 0) return false;
    auto cellFree = [&](int i, int& x, int& y) {
        if (building->m_outputX[i] < 0 || building->m_outputY[i] < 0) return false;
        x = building->m_cx + building->m_outputX[i];
        y = building->m_cy + building->m_outputY[i];
        if ((unsigned)x >= (unsigned)g_mapW || (unsigned)y >= (unsigned)g_mapH) return false;
        return g_gridGround1[x * MAP_MAX + y] == 0;                    // < 0x1FFFFF: no object
    };
    int ex, ey, beyond;
    if (cellFree(1, ex, ey))      beyond = 2;                          // B, then 2 below
    else if (cellFree(2, ex, ey)) beyond = -2;                         // C, then 2 above
    else return false;
    ++g_playerStats[building->m_player][3];             // p * 0x80 + 0x0C
    if (building->m_type == 0x6C) SpawnTeleportFlash(ax, ay);
    CMobileUnit* unit = CreateUnitObject(ax, ay, building->m_player, unitType);
    if (!unit) return false;                             // unsupported product or no free unit slot
    unit->OrderDriveOut(ex * MAP_CELL + MAP_CELL / 2, ey * MAP_CELL + MAP_CELL / 2);
    const int by = ey + beyond;
    if (by >= 0 && by < g_mapH)
        unit->QueueMove(ex * MAP_CELL + MAP_CELL / 2, by * MAP_CELL + MAP_CELL / 2);
    if (building->m_rallyX >= 0 && building->m_rallyX <= g_mapW * MAP_CELL &&
        building->m_rallyY >= 0 && building->m_rallyY <= g_mapH * MAP_CELL)
        unit->QueueMove(building->m_rallyX, building->m_rallyY);
    return true;
}

// ===========================================================================
// Destroy: +0x69 = 1, the destruction sequence unless
//  one runs, the map blast at the centre (0x3C sentries, 0xAF others)
//  event 2 (sentry) / 3 (building) for the owner, and the sentry gun
//  objects whose +0x68 is this building go.
//  The HQ (0x64) first sets every player's home view (SetHome
//  players 0..) to its centre, so Home jumps to the lost HQ.
// ===========================================================================
void CBuilding::Destroy()
{
    if (m_destroyed) return;
    m_destroyed = true;
    if (m_seq == 0) SetSequence(2);

    const bool sentry = m_type >= 25 && m_type <= 29;
    const int x = (m_cx + m_w / 2) * MAP_CELL + MAP_CELL / 2;
    const int y = (m_cy + m_h / 2) * MAP_CELL + MAP_CELL / 2;
    if (m_type == 100)
        for (int p = 0; p <= 0; ++p)                   // 0 in a single game
            g_Map.SetHome(x, y, p);
    g_Map.StartShake(sentry ? 60 : 175, x, y);
    AddGameEvent(sentry ? 2 : 3, (m_cx * 2 + m_w) * 16, (m_cy * 2 + m_h) * 16, m_player);

    for (int i = 0; i < g_unitCount[m_player]; ++i)
        if (CMobileUnit* u = g_units[m_player][i])
            if (u->m_parent == this) u->m_hp = 0;
}

// ===========================================================================
// ShootInfiltrators (only while +0x114 != 0, from Update).
//  Skipped entirely on a network client (taken as false, see Update).
//  +0x11C counts down by the frame's ticks while > 0. When +0x118 == 1 and
//  +0x11C <= 0: +0x11C = 0xF0, and every cell of the footprint (x +0x04..+0x14,
//  y +0x08..+0x18) of the air grid is checked: a mobile unit id
//  of another player whose object is type 0x28 gets +0x34 = 0 and a
//  projectile (target id +0x2688 = unit +0x3C, added). +0x118 is cleared every call.
//  NOT original: the units are found from the lists (their cell inside the
//  footprint) instead of the air grid, which isn't stamped with units here;
//  unit +0x34 = 0 is not reproduced (meaning unknown, +0x34 is maxHp here).
// ===========================================================================
void CBuilding::ShootInfiltrators()
{
    if (m_11C > 0) m_11C -= g_ticks;
    if (m_118 == 1 && m_11C <= 0) {
        m_11C = 0xF0;
        for (int p = 0; p < MAX_PLAYERS; ++p) {
            if (p == m_player) continue;
            for (int i = 0; i < g_unitCount[p]; ++i) {
                CMobileUnit* u = g_units[p][i];
                if (!u || u->m_dead || u->m_type != 0x28) continue;
                const int cx = u->m_x >> 5, cy = u->m_y >> 5;
                if (cx < m_cx || cx >= m_cx + m_w || cy < m_cy || cy >= m_cy + m_h) continue;
                const int h = u->m_airborne ? AIR_HEIGHT : 0;      // unit +0x88
                CProjectile* shot = new CProjectile;
                shot->Init(10, 1000, u->m_x, u->m_y + h - 15, u->m_x, u->m_y + h + 10, u->m_player);
                if (!AddProjectile(shot, 1, p, i)) delete shot;
            }
        }
    }
    m_118 = 0;
}

// ===========================================================================
// SetSequence(s): s 1 is refused once +0x100 or +0x101 is set; while
//  sequence 1 runs, 2 marks +0x100 and replaces it. Clears the selection
//  (+0x88..+0x8A), +0x104 = s, +0x10C = +0x108, +0x110 = 1.
// ===========================================================================
void CBuilding::SetSequence(int s)
{
    if (s == 1 && (m_seqDone[0] || m_seqDone[1])) return;
    if (m_seq == 1) {
        if (s == 2) m_seqDone[0] = true;
        else if (s == 1) return;
    }
    if (m_seq == 2 && s == 2) return;
    memset(m_selected, 0, sizeof m_selected);
    m_seq = s;
    m_seqLeft = m_seqCount;
    m_seqTimer = 1;
}

// ===========================================================================
// the sequence, two steps per tick. When the timer runs out: hit
//  points are kept >= 0 and, while explosions are left, one goes off at a random
//  point of the footprint (x = cx*32 + 10 + rand(w*32 - 20), y alike):
//    sentry: splash 0x32 (own player, kind 0) + e_turret 0..0x2D
//    other:  splash 0x50 if rand(15) <= 5, else 0x32 + e_bubg 0..0x53
//  (delay 2, added; type 6, or 7 when the flag is clear), sound 0x18
//  first when rand(7) == 2, then sound 0x19; next timer 0x5A + rand(15).
//  NOT reconstructed: three debris projectiles each of kind 0x0E and 0x0D
//  (speed 0x50, own random paths) unless on a network client.
//  When none are left: sequence 2 counts the loss (+ p*0x80: +0x18
//  sentries, +0x08 buildings), +0x101 = 1, +0x104 = 0 and returns false;
//  sequence 1 sets +0x100 and returns true.
// ===========================================================================
bool CBuilding::SequenceStep()
{
    const bool sentry = m_type >= 25 && m_type <= 29;
    for (int t = 0; t < 2 * g_ticks; ++t) {
        if (--m_seqTimer > 0) continue;
        if (m_hp < 0) m_hp = 0;
        if (--m_seqLeft <= 0) {
            const int s = m_seq;
            m_seq = 0;
            if (s == 2) {
                if ((unsigned)m_player < MAX_PLAYERS)  // p*0x80: +0x18 / +0x08
                    ++g_playerStats[m_player][sentry ? STAT_SENTRIES_LOST : STAT_BUILDINGS_LOST];
                m_seqDone[1] = true;
                return false;
            }
            m_seqDone[0] = true;
            return true;
        }
        if (Random(7) == 2)                            // (0x18, cx * 32, cy * 32, 0, 0)
            g_Sound.PlayExplosion(SFX_EXPL_BUILDING, m_cx * MAP_CELL, m_cy * MAP_CELL);
        const int x = m_cx * MAP_CELL + 10 + Random((WORD)(m_w * MAP_CELL - 20));
        const int y = m_cy * MAP_CELL + 10 + Random((WORD)(m_h * MAP_CELL - 20));
        CEffect* e = new CEffect;
        if (sentry) {
            SplashDamage(x, y, 0x32, m_player, 0);
            e->Init(x, y, 2, g_spr_e_turret, 0, 0x2D, 1, true);
            e->m_blast = BLAST_BIG;
        } else {
            SplashDamage(x, y, Random(15) <= 5 ? 0x50 : 0x32, m_player, 0);
            e->Init(x, y, 2, g_spr_e_bubg, 0, 0x53, 1, true);
            e->m_blast = BLAST_HUGE;
        }
        e->m_type = 6;
        AddEffect(e);
        g_Sound.PlayExplosion(SFX_EXPL_BUILDING2, m_cx * MAP_CELL, m_cy * MAP_CELL);
        SpawnDebris(x, y, m_player);                   // kinds 0x0E / 0x0D
        m_seqTimer = 0x5A + Random(15);
    }
    return true;
}

bool CBuilding::IsAnimated() const
{
    if (m_state < 0 || m_state > 7) return false;
    return m_range[m_state] != m_range[m_state + 1] - 1;
}

// ===========================================================================
// Update – the parts that drive the picture.
//  The animation step erases the old frame from the shadow / depth masks
// when +0x5C is set. Not reconstructed yet
//  destruction, the map object frame update
// production and the
//  call at the end (is SequenceStep, ShootInfiltrators).
// ===========================================================================
bool CBuilding::Update()
{
    const bool keep = g_remoteSim && !m_netKill && !m_destroyed;       // only the server destroys
    if (keep && m_hp < 1) m_hp = 1;
    // blink counter, once per tick (+0x14C flashing is not reconstructed)
    for (int t = 0; t < g_ticks; ++t) {
        if (--m_blinkTimer <= 0) {
            m_blinkTimer = 3;
            if (++m_blink >= 16) m_blink = 0;
        }
    }

    int state = 3;
    for (int t = g_ticks; t > 0; --t) {
        // the target blink, phase toggles every 5 ticks, 8 times
        if (m_hitBlinkOn && --m_hitBlinkTimer <= 0) {
            m_hitBlinkPhase = !m_hitBlinkPhase;
            m_hitBlinkTimer = 5;
            if (--m_hitBlinkCount <= 0) m_hitBlinkOn = false;
        }
        // construction / repair: up to 150 hit points move per tick
        if (m_pendingHp != 0) {
            for (int i = 0; i < 150; ++i) {
                if (m_pendingHp > 0) { m_hp++; m_pendingHp--; }
                if (m_pendingHp < 0) { m_hp--; m_pendingHp++; }
            }
        }
        // animation inside the current state's range
        if (IsAnimated() && --m_animTimer <= 0) {
            m_animTimer = m_animDelay;
            if (m_animShadow) {                        // the old frame leaves the masks
                const int f = m_range[m_state] + m_anim;
                if (f >= 0 && f < 30) {
                    const int x = m_cx * MAP_CELL + m_offX, y = m_cy * MAP_CELL + m_offY;
                    EraseShadowTile(x, y, g_buildShadow[m_kind][f]);
                    EraseDepthTile(x, y, g_buildMask[m_kind][f]);
                }
            }
            if (++m_anim >= m_range[m_state + 1] - m_range[m_state])
                m_anim = 0;
        }
        if (m_pendingHp == 0 && m_building) {
            m_building = false;
            // sentries get their turret unless on a network client;
            // network check not reconstructed, taken as false.
            // The returned object's +0x68 gets this building's map object id (+0x90).
            switch (m_type) {
            case 25: SetTurretParent(CreateUnitObject(m_cx, m_cy,     m_player, 0x6D), this); break;
            case 26: SetTurretParent(CreateUnitObject(m_cx, m_cy,     m_player, 0x6E), this); break;
            case 27: SetTurretParent(CreateUnitObject(m_cx, m_cy,     m_player, 0x6F), this); break;
            case 28: SetTurretParent(CreateUnitObject(m_cx, m_cy + 1, m_player, 0x70), this); break;
            case 29: SetTurretParent(CreateUnitObject(m_cx, m_cy + 1, m_player, 0x71), this); break;
            }
        }
        // neutral (player 2) buildings skip the smoke step
        // (not reconstructed) and production; so does the mode
        if (!m_building && !m_destroyed && m_hp > 0 &&
            m_player >= 0 && m_player < 2 && !g_71CEFB) {
            // every line below +0x144 (no production for 0x69..0x6B)
            // tick in the second: the game clock (NOT original: kept per building)
            const int phase = m_productionClock[0] = (m_productionClock[0] + 1) % 60;
            for (int slot = 0; slot < m_144 && slot < 5; ++slot) {
                if (m_type == 0x69 || m_type == 0x6A || m_type == 0x6B) break;
                if (!ProduceTick(this, slot, phase)) continue;
                if (TryReleaseProduct(this, m_productionProduct[slot])) {
                    m_productionReady[slot] = 0;
                    m_productionProgress[slot] = 0;
                } else if (++m_productionReady[slot] == 0xF0) {             // 4 s blocked: event 5
                    AddGameEvent(5, (m_cx * 2 + m_w) * 16, (m_cy * 2 + m_h) * 16, m_player);
                }
            }
        }
        if (m_building) {                              // by hit points: thirds
            int third = m_maxHp / 3;
            state = 2;
            if (m_hp < third * 2) state = 1;
            if (m_hp < third)     state = 0;
        } else if (m_destroyed) {
            state = 5;
        } else {
            state = (m_hp <= m_maxHp / 2) ? 4 : 3;
            if (m_hp <= 0 && !keep) {
                Destroy();                              // one-shot death path
                state = 5;
            }
        }
    }
    if (g_ticks <= 0)                                  // no tick: the state stays
        return true;
    if (m_player == 2) state = 6;                      // neutral

    if (m_state != state) {
        m_state = state;
        m_anim = 0;
        m_lastAnim = 0;
        m_animTimer = m_animDelay;
        g_Map.m_dirty = 1;                             // after
    } else if (m_lastAnim != m_anim) {
        m_lastAnim = m_anim;                           // (map object frame)
    }
    if (m_114 != 0) ShootInfiltrators();
    // a running sequence decides the result
    if (m_seq != 0) return SequenceStep();
    return true;
}

// ===========================================================================
//  Draw – what the map object (static frames) and
//  (animated frames) do together: shadow, sprite, depth mask. Static frames are
//  blue unless the owner is player 1; animated ones are blue only
//  for player 0. Before its own shadow every map object gets a ground shadow
//  from units\turrets_shadow, subtracted from the
//  screen (half strength when == 2, else a
//  quarter), chosen by the id subtype ((+0x90 >> 19) & 7, set)
//    0 (types 30..100, 102, 103)  frame 2 at y + 16
//    7 (types 101, 104..107)      frame 1 at y + 16
//    3 / 6 (sentries 25..29)      frame 0 at y   (their sentry0?.sha are empty)
// ===========================================================================
int CBuilding::FrameIndex() const
{
    if (m_state < 0 || m_state > 7) return -1;
    const int first = m_range[m_state], end = m_range[m_state + 1], f = first + m_anim;
    return first > end - 1 || f >= 30 ? -1 : f;        // empty range: nothing to draw
}

SowFrame CBuilding::Frame() const
{
    const int f = FrameIndex();
    if (f < 0) return NULL;
    const bool blue = IsAnimated() ? m_player == 0 : m_player != 1;
    return (blue ? g_buildBlue : g_buildGreen)[m_kind][f];
}

void CBuilding::Draw(WORD* bits, int pitch)
{
    const int f = FrameIndex();
    if (f < 0) return;

    int x = m_cx * MAP_CELL + m_offX;                  // map object +0x04 / +0x08
    int y = m_cy * MAP_CELL + m_offY;

    {
        extern int g_gameMode;                         // (Script.cpp)
        int sf = 0, sy = y;
        if (m_type >= 25 && m_type <= 29) sf = 0;
        else if (m_type == 101 || (m_type >= 104 && m_type <= 107)) { sf = 1; sy += 16; }
        else { sf = 2; sy += 16; }
        DrawSpriteSubtract(x, sy, g_spr_turrets_shadow[sf], bits, pitch, g_gameMode == 2);
    }

    DrawSpriteShadow(x, y, g_buildShadow[m_kind][f], bits, pitch, false);
    StampShadowTile(x, y, g_buildShadow[m_kind][f]);
    SowFrame frame = Frame();
    if (IsAnimated()) {                                // in-between frames of mods
        const SowFrame* frames = (m_player == 0 ? g_buildBlue : g_buildGreen)[m_kind];
        const int next = f + 1 < m_range[m_state + 1] ? f + 1 : m_range[m_state];
        if (next < 30) frame = FrameBefore(frame, frames[next], m_animDelay - m_animTimer, m_animDelay);
    }
    DrawSprite(x, y, false, frame, bits, pitch);
    if (m_hitBlinkOn && m_hitBlinkPhase)               // the frame again
        DrawSpriteHalfAdd(x, y, frame, bits, pitch);
    StampDepthTile(x, y, g_buildMask[m_kind][f], true);
}

// ===========================================================================
// CreateUnit (building part)
// ===========================================================================
CBuilding* CreateBuilding(int cx, int cy, int player, int type, bool instant)
{
    if ((unsigned)player >= MAX_PLAYERS) return NULL;
    int slot = 0;
    while (slot < g_buildingCount[player] && g_buildings[player][slot]) ++slot;
    if (slot >= MAX_BUILDINGS) return NULL;
    return CreateBuildingAt(slot, cx, cy, player, type, instant);
}

void RemoveBuilding(int player, int slot)
{
    delete g_buildings[player][slot];
    g_buildings[player][slot] = NULL;
    RebuildBlockMap();
}

CBuilding* CreateBuildingAt(int slot, int cx, int cy, int player, int type, bool instant)
{
    static unsigned s_serial;
    CBuilding* b = new CBuilding;                      // operator new(0x3A0)
    if (!b->Init(cx, cy, player, type)) { delete b; return NULL; }
    b->m_serial = ++s_serial;
    g_buildings[player][slot] = b;
    if (slot >= g_buildingCount[player]) g_buildingCount[player] = slot + 1;

    if (instant) {
        b->CompleteConstruction();
        if (player == 2) b->m_hp = b->m_maxHp / 2;
    }
    // counters + player * 0x80: +0x14 sentries, +0x04 other buildings
    // (only when not instant); with ten zeros clears the production slots
    if (!instant)
        ++g_playerStats[player][(type >= 25 && type <= 29) ? STAT_SENTRIES : STAT_BUILDINGS];
    return b;
}

// ===========================================================================
// ===========================================================================
CBuilding* GetBuilding(int player, int index)
{
    if ((unsigned)player >= MAX_PLAYERS || index < 0 || index >= MAX_BUILDINGS) return NULL;
    return g_buildings[player][index];
}

// ===========================================================================
// Renew(player, index, owner id 0): keeps cell, type, the five EDT
//  products (+0x164..) and parameters (+0x180..) and +0x144, then:
//    owner = the other player with the most damage dealt (+0x7C, > 0); none:
//            1 in a single game, else rand
// removes the old one, builds
//    the new one from scratch, restores the products; +0x144 is the old
//    value if the old owner was 2, 0 if the old value was 0; not for the HQ: event 1 for the
//    new owner at the centre.
// ===========================================================================
CBuilding* RenewBuilding(int player, int index)
{
    CBuilding* old = GetBuilding(player, index);
    if (!old) return NULL;
    const int cx = old->m_cx, cy = old->m_cy, type = old->m_type, lines = old->m_144;
    int values[10];
    for (int k = 0; k < 5; ++k) { values[k] = old->m_productionBase[k]; values[k + 5] = old->m_productionParam[k]; }
    int owner = -1, best = 0;
    for (int q = 0; q < 3; ++q)
        if (old->m_damageBy[q] > best && q != player) { best = old->m_damageBy[q]; owner = q; }
    if (owner < 0) owner = player == 2 ? 2 : 1;        // neutral stays neutral (meteors of code mods)
    delete old;
    g_buildings[player][index] = NULL;
    while (g_buildingCount[player] > 0 && !g_buildings[player][g_buildingCount[player] - 1])
        --g_buildingCount[player];

    CBuilding* b = CreateBuilding(cx, cy, owner, type, false);
    if (!b) {                                          // new owner's list is full: the old owner keeps it
        owner = player;
        b = CreateBuilding(cx, cy, owner, type, false);
    }
    if (!b) return NULL;
    b->SetupProduction(values);
    if (player == 2) b->m_144 = lines;
    if (lines == 0) b->m_144 = 0;
    if (player != 2 && b->m_144 < 1 && b->m_productionCount > 0) b->m_144 = 1;   // NOT original: renewed with level 1
    if (type != 100)
        AddGameEvent(1, (b->m_cx * 2 + b->m_w) * 16, (b->m_cy * 2 + b->m_h) * 16, owner);
    RebuildBlockMap();
    return b;
}

void FreeBuildings()
{
    for (int p = 0; p < MAX_PLAYERS; ++p) {
        for (int i = 0; i < MAX_BUILDINGS; ++i) {
            delete g_buildings[p][i];
            g_buildings[p][i] = NULL;
        }
        g_buildingCount[p] = 0;
    }
}

// ===========================================================================
// (per player, after the input / AI step and the power pass)
//  every building's Update; when it returns false the slot is cleared
// (renew / remove). After a true Update, and on the
//  renewed building, (destruction sound pan, not reconstructed).
// ===========================================================================
void UpdateBuildings(int p)
{
    if ((unsigned)p >= MAX_PLAYERS) return;
    {
        for (int i = 0; i < g_buildingCount[p]; ++i) {
            CBuilding* b = g_buildings[p][i];
            if (b && !b->Update()) {
                if (g_remoteSim) continue;             // the server removes or renews it
                // sentries, the HQ and the mode go
                // the other buildings come back
                const bool sentry = b->m_type >= 25 && b->m_type <= 29;
                if (sentry || b->m_type == 100 || g_71CEFB) RemoveBuilding(p, i);
                else
                    RenewBuilding(p, i);
            }
        }
    }
}

// ===========================================================================
//  End of CScript::Serialize: advancers are linked to their HQ
// ===========================================================================
void LinkAdvancers()
{
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int q = 0; q < g_unitCount[p]; ++q) {
            CMobileUnit* u = g_units[p][q];
            if (!u || u->m_type != 0x28) continue;
            for (int i = 0; i < g_buildingCount[p]; ++i) {
                CBuilding* b = GetBuilding(p, i);
                if (b && b->m_type == 100 && b->m_advancer == 0) { b->m_advancer = u->m_id; break; }
            }
        }
}

// ===========================================================================
// advancer respawn, players 0 and 1
//    skipped when [p] (mission: no advancer for p) or
// (a networked client)
//    player 0 only in a single game or modes 0x18 / 0x19
//      and on land 7 only once the reinforcements came
//    player 1 only in a single game.
//    Every HQ (type 0x64) of the list whose +0xFC no longer names a unit
// event 9 at
//    ((cx + 1) * 32, (cy + 1) * 32), +0xFC = the new id (or 0).
// ===========================================================================
extern int  g_70D71C, g_70D720;                        // Script.cpp
extern BYTE g_70D710;
extern int  g_lastLevel;
void RespawnAdvancers()
{
    if (g_remoteSim) return;                           // the server sends them
    for (int p = 0; p <= 1; ++p) {
        if ((p == 0 ? g_70D71C : g_70D720) != 0) continue;
        if (p == 0 && g_prevSelection != -1 && g_prevSelection != 0x18 && g_prevSelection != 0x19) continue;
        if (p == 1 && g_prevSelection != -1) continue;
        if (p == 0 && !g_70D710 && g_lastLevel == 7) continue;
        for (int i = 0; i < g_buildingCount[p]; ++i) {
            CBuilding* b = GetBuilding(p, i);
            if (!b || b->m_type != 100) continue;
            if (UnitById(b->m_advancer)) { b->m_advancerWait = ADVANCER_SPAWN_TICKS; continue; }
            if ((b->m_advancerWait -= g_ticks) > 0) continue;
            b->m_advancerWait = ADVANCER_SPAWN_TICKS;
            const int cx = b->m_cx + 1, cy = b->m_cy + 1;
            CMobileUnit* u = CreateUnitObject(cx, cy, p, 0x28);
            AddGameEvent(9, cx * 32, cy * 32, p);                  // "PVT znicen"
            b->m_advancer = u ? u->m_id : 0;
        }
    }
}

// ===========================================================================
// (the building pass): every player's list in order
// ===========================================================================
void DrawBuildings()
{
    ScreenLock sc;
    if (!sc.ok) return;
    // NOT original order: the sentry bases (types 25..29) first, so a building
    // placed before a neighbouring tower is never covered by the tower's base;
    // then the other buildings in list order
    for (int pass = 0; pass < 2; ++pass)
        for (int p = 0; p < MAX_PLAYERS; ++p)
            for (int i = 0; i < g_buildingCount[p]; ++i)
                if (CBuilding* b = g_buildings[p][i]) {
                    const bool sentry = b->m_type >= 25 && b->m_type <= 29;
                    if (sentry == (pass == 0)) b->Draw(sc.bits, sc.pitch);
                }
}

// is called for every building after its sprite pass. The original
// draws its selection graphic and invokes for the health indicator.
void DrawBuildingSelection(int player)
{
    if ((unsigned)player >= MAX_PLAYERS) return;
    for (int i = 0; i < g_buildingCount[player]; ++i) {
        CBuilding* b = g_buildings[player][i];
        if (!b || !b->m_selected[player] || b->m_destroyed) continue;
        const int left = b->m_cx * MAP_CELL - g_scrollX;
        const int top = b->m_cy * MAP_CELL - g_scrollY;
        const int right = (b->m_cx + b->m_w) * MAP_CELL - g_scrollX;
        const int bottom = (b->m_cy + b->m_h) * MAP_CELL - g_scrollY;
        if (right < 0 || bottom < 0 || left > g_screenW || top > g_screenH) continue;

        // The original uses the building's selection-frame sprite;
        // not reconstructed yet. The temporary GDI corner ticks
        // that stood in for it were removed.

    }
}
