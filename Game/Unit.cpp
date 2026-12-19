// Unit.cpp – mobile-unit objects, see Unit.h
// CreateObject Init graphics Init
// tick graphics tick (weapon state machine)
// aim / rotate target search fire
// graphics draw muzzle flash
#include "Unit.h"
#include "Renderer.h"
#include "PlayerInput.h"
#include "SowGlobals.h"
#include "LoadingScreen.h"
#include "Building.h"
#include "LevelMap.h"
#include "Sound.h"
#include "SpritePack.h"
#include "Projectile.h"
#include "InGameUI.h"
#include "GameFrame.h"
#include "ComputerPlayer.h"
#include "Aircraft.h"
#include "SpriteFont.h"
#include "MapObjects.h"
#include <climits>
#include <math.h>
#include <vector>
#include <utility>
#include <algorithm>

CMobileUnit* g_units[3][MAX_UNITS];
int    g_unitCount[3];

// ---------------------------------------------------------------------------
//  Per type, from three switches on type - 1:
//    Init: hit points +0x30 (bytes, jumps)
//      airborne +0x4B (type 40)
//    graphics Init (bytes, jumps): kind +0x54
//      (kUnitNames index), fire +0x58 (g_unitFire), y offset +0x60 (then
//      -10 / -4 / -16 by type, bytes), directions +0x50; weapon
// projectile kind / value (+0x34
//      +0x38), reload; the firing sequence after the
//      fixed entry 0 {0, -1, -1, 1}, step delay +0x210
//    body Init (bytes, jumps): chassis +0x1C
//      (kChNames index), track frames +0x48, frame delay +0x50, speed +0x18,
//      directions +0x08, y offset +0x2C (same -10 / -4 / -16, bytes)
//    fire sound (bytes, jumps), -1 none
// ---------------------------------------------------------------------------
struct UnitDef {
    int type, hp;
    int kind, fire, offY, dirs;                        // graphics part, kind -1 = none
    int rangeMin, rangeMax, spread, shots, projKind, projValue;
    int reload, reloadSpread, stepDelay, sound;
    int seqCount;
    CMobileUnit::SeqEntry seq[6];
    int chassis, anims, animDelay, speed, bodyDirs, bodyOffY;   // body part, chassis -1 = none
    bool airborne;
};
#define S_(a,b,c,d) {a,b,c,d}
static const UnitDef kUnitDefs[] = {
 // type  hp  kind fire offY dirs  min max spr sh proj val  rel rsp step sound
 {  1, 180,   0, -1, -10, 32,   0,  9, 10, 1,  1, 13, 120, 24, 15, SFX_ANTIAIR_01,  2, {S_(0,-1,0,1),S_(0,-1,1,1)},
    0,  3,  8, 0x12, 32, -10, false },                                              // 1AA  on chA
 {  2, 400,   5, -1,   0, 32,   0,  9, 10, 1,  1, 15, 120, 24, 15, SFX_ANTIAIR_01,  4, {S_(0,-1,0,1),S_(0,-1,2,1),S_(0,-1,1,1),S_(0,-1,3,1)},
    1,  3,  8, 0x0E, 32,  -4, false },                                              // 2AA  on chB
 {  3, 550,  10, -1,  -4, 32,   0,  9, 10, 1,  1, 17, 120, 24, 15, SFX_ANTIAIR_01,  6, {S_(0,-1,0,1),S_(0,-1,1,1),S_(0,-1,2,1),S_(0,-1,3,1),S_(0,-1,4,1),S_(0,-1,5,1)},
    2,  3, 11, 0x0A, 32,  -4, false },                                              // 3AA  on chC
 {  4, 180,   1,  0, -10, 32,   2,  8, 10, 1,  3, 32,  72, 14,  5, SFX_ARTILERY_01, 2, {S_(0,0,0,1),S_(0,1,-1,1)},
    0,  3,  7, 0x0F, 32, -10, false },                                              // 1A
 {  5, 360,   6,  2,  -4, 32,   3,  9, 20, 1,  4, 69,  72, 14, 10, SFX_ARTILERY_02, 2, {S_(1,0,0,1),S_(1,1,-1,1)},
    1,  3,  8, 0x0C, 32,  -4, false },                                              // 2A
 {  6, 450,  11,  4,  -4, 32,   4, 10, 10, 1,  4, 85,  72, 14, 10, SFX_ARTILERY_03, 5, {S_(1,0,0,1),S_(1,1,-1,1),S_(0,-1,-1,1),S_(2,2,1,1),S_(2,3,-1,1)},
    2,  3, 13, 0x08, 32,  -4, false },                                              // 3A
 {  7, 180,   2,  1, -10, 32,   0,  6, 10, 1,  6, 20,  72, 14, 10, SFX_CANON_01,    2, {S_(0,0,0,1),S_(0,1,-1,1)},
    0,  3,  5, 0x16, 32, -10, false },                                              // 1C
 {  8, 360,   7,  3,  -4, 32,   0,  7, 10, 1,  6, 24,  72, 14, 10, SFX_CANON_02,    2, {S_(1,0,0,2),S_(1,1,-1,1)},
    1,  3,  6, 0x12, 32,  -4, false },                                              // 2C
 {  9, 500,  12,  5,  -4, 32,   0,  8, 10, 1,  6, 26,  72, 14, 10, SFX_CANON_03,    2, {S_(1,0,0,3),S_(1,1,-1,1)},
    2,  3, 10, 0x0E, 32,  -4, false },                                              // 3C
 { 10, 240,   3, -1, -10, 32,   0,  4, 10, 1,  9,  3,   2,  0,  8, SFX_FLAMER_01,   1, {S_(0,-1,0,1)},
    0,  3,  4, 0x14, 32, -10, false },                                              // 1F
 { 11, 430,   8, -1,  -4, 32,   0,  5, 10, 1,  9,  6,   2,  0,  8, SFX_FLAMER_01,   1, {S_(0,-1,0,1)},
    1,  3,  8, 0x11, 32,  -4, false },                                              // 2F
 { 12, 600,  13, -1,   3, 32,   0,  6, 10, 1,  9,  5,   2,  0,  8, SFX_FLAMER_01,   1, {S_(0,-1,0,2)},
    2,  3, 11, 0x0C, 32,  -4, false },                                              // 3F
 { 13, 210,   4, -1, -10, 32,   0,  5,  5, 1, 27, 70, 180, 36, 10, SFX_SPECIAL_01,  1, {S_(0,-1,0,1)},
    0,  3,  7, 0x10, 32, -10, false },                                              // 1S
 { 14, 400,   9, -1,  -4, 32,   0,  6,  5, 1, 28,133, 180, 36, 10, -1,              1, {S_(0,-1,0,1)},
    1,  3,  8, 0x0F, 32,  -4, false },                                              // 2S
 { 15, 550,  14, -1,  -4, 32,   0,  7,  1, 1, 29, 75, 180, 36,  4, -1,              3, {S_(0,-1,0,1),S_(0,-1,0,1),S_(0,-1,0,1)},
    2,  3, 12, 0x0A, 32,  -4, false },                                              // 3S
 { 40, 800,  15, -1,   0, 32,   0, 10,  1, 1, 31, 64, 180, 36,  4, -1,              1, {S_(0,-1,0,1)},
    3,  0,  0, 0x1E, 32,   0, true  },                                              // 1I (type 0x28)
 { 41,1100,  20, -1, -16, 16,   2,  8,  1, 1, 27, 18,  18,  2,  4, SFX_WALKER_01,   1, {S_(0,-1,0,2)},
    4, 10,  8, 0x14, 16, -16, false },                                              // 5W1
 { 42, 900,  21, -1, -16, 16,   2,  9,  1, 1,  1, 21, 180, 36,  4, SFX_ANTIAIR_01,  4, {S_(0,-1,0,1),S_(0,-1,1,1),S_(0,-1,2,1),S_(0,-1,3,1)},
    4, 10,  6, 0x0F, 16, -16, false },                                              // 5W2
 { 43,1000,  22, -1, -16, 16,   2,  6,  1, 1, 34, 22,   0,  0,  8, SFX_WALKER_03,   4, {S_(0,-1,0,1),S_(0,-1,1,1),S_(0,-1,2,1),S_(0,-1,3,1)},
    4, 10,  6, 0x14, 16, -16, false },                                              // 5W3
 { 44,1100,  23,  8, -16, 16,   2, 11, 24, 1,  7,  7,   2,  1,  2, -1,              3, {S_(0,0,0,1),S_(1,0,-1,1),S_(2,1,-1,1)},
    4, 10,  6, 0x0F, 16, -16, false },                                              // 5W4
 { 45,1200,  24, -1, -16, 16,   0,  1,  1, 1, 30,920, 180, 36,  4, SFX_WALKER_05,   1, {S_(0,-1,0,1)},
    4, 10,  6, 0x14, 16, -16, false },                                              // 5W5
 { 46,1000,  -1, -1,   0, 32,   0,  0,  0, 0,  0,  0,   0,  0, 10, -1,              0, {},
    5,  3,  3, 0x1E, 16,  -4, false },                                              // chN (no graphics part)
 // the sentry turrets (no body). NOT original reloads: 0x6E AA 120 -> 168 ticks (2.8 s),
// 0x6F plasma 39 -> 63 ticks (1.05 s), 0x6D cannon 72 -> 79 ticks (1.32 s) at 60 ticks/s
 { 0x6D, 200, 17,  7, -11, 32,  0,  6,  1, 1, 0x06, 39,  79, 14, 10, SFX_TURET_01, 2, {S_(0,0,0,1),S_(0,1,-1,1)},
    -1, 0, 0, 0, 0, 0, false },                                                     // tur_02 (sentry01)
 { 0x6E, 200,  5, -1,  -2, 32,  0,  9,  1, 1, 0x01, 15, 168, 24, 15, SFX_TURET_02, 4, {S_(0,-1,0,1),S_(0,-1,2,1),S_(0,-1,1,1),S_(0,-1,3,1)},
    -1, 0, 0, 0, 0, 0, false },                                                     // 2AA (sentry02)
 { 0x6F, 200, 18, -1, -20, 32,  0,  7,  1, 1, 0x0B, 40,  63, 12, 10, SFX_TURET_03, 2, {S_(0,-1,0,1),S_(0,-1,-1,1)},
    -1, 0, 0, 0, 0, 0, false },                                                     // tur_03 (sentry02)
 { 0x70, 200, 16,  6, -17, 32,  0,  8, 16, 1, 0x07, 16,   1,  0,  5, SFX_TURET_04, 3, {S_(0,0,0,1),S_(1,1,-1,1),S_(2,2,-1,1)},
    -1, 0, 0, 0, 0, 0, false },                                                     // tur_01 (sentry03)
 { 0x71, 200, 19, -1, -31, 32,  2, 10, 20, 6, 0x02,  6,  70, 14,  1, SFX_TURET_05, 3, {S_(0,-1,0,1),S_(0,-1,1,1),S_(0,-1,2,1)},
    -1, 0, 0, 0, 0, 0, false },                                                     // tur_05 (sentry03)
};
#undef S_

static const UnitDef* FindDef(int type)
{
    for (const UnitDef& g : kUnitDefs)
        if (g.type == type) return &g;
    return NULL;
}

bool GetUnitRange(int type, int& rangeMin, int& rangeMax)
{
    const UnitDef* d = FindDef(type);
    if (!d || d->kind < 0 || d->rangeMax <= 0) return false;
    rangeMin = d->rangeMin;  rangeMax = d->rangeMax;
    return true;
}

bool GetUnitPreview(int type, int player, UnitPreview& out)
{
    out = UnitPreview();
    const UnitDef* d = FindDef(type);
    if (!d) return false;
    const bool blue = player == 0;
    if (d->chassis >= 0 && d->chassis < CH_KINDS) {
        const int dirs = d->bodyDirs ? d->bodyDirs : 1;
        out.body = (blue ? g_chBlue : g_chGreen)[d->chassis][type == 0x28 ? 0 : 8 % dirs];
        out.bodyOffY = d->bodyOffY;
    }
    if (d->kind >= 0 && d->kind < UNIT_KINDS && d->dirs > 0) {
        out.gun = (blue ? g_unitBlue : g_unitGreen)[d->kind][15 % d->dirs];
        out.gunOffY = d->offY;
    }
    return out.body || out.gun;
}

static int RandN(int n) { return n > 0 ? rand() % n : 0; }
static void ReleaseCells(const CMobileUnit* u);

// +0x4C, set by Init (tables)
bool IsAntiAirType(int type)
{
    return type == 1 || type == 2 || type == 3 || type == 0x2A || type == 0x6E;
}
static bool s_air = false;                             // the unit being stepped flies, see Blocked()

// ===========================================================================
// GetDir(x1, y1, x2, y2, n): the angle from (x1, y1) to (x2, y2)
//  in degrees (fpatan, 0 = east, counter-clockwise), rounded to n sectors and
//  mapped by the tables (32) / (16) to the sprite
//  directions: 0 = north, clockwise; east = n / 4
// ===========================================================================
static int GetDir(int x1, int y1, int x2, int y2, int n)
{
    if (n <= 0) return 0;
    double a = atan2((double)(y1 - y2), (double)(x2 - x1)) * 180.0 / 3.14159265358979;
    if (a < 0) a += 360.0;
    const double step = 360.0 / n;
    int idx = (int)((a + step / 2) / step) % n;
    return ((n / 4 - idx) % n + n) % n;
}

// ===========================================================================
// one step of *dir toward target along the shorter way
// ===========================================================================
static void RotateStep(int& dir, int target, int n)
{
    int diff = ((target - dir) % n + n) % n;
    if (diff == 0) return;
    dir = (diff <= n / 2) ? (dir + 1) % n : (dir + n - 1) % n;
}

// ===========================================================================
// Init (positions, hit points and the graphics / weapon part)
//  Not reconstructed: the body part (+0x08), the map object id (+0x3C).
// ===========================================================================
bool CMobileUnit::Init(int cx, int cy, int player, int type)
{
    const UnitDef* d = FindDef(type);
    if (!d) {
        SowLog("CreateObject: unit type %d not reconstructed", type);
        return false;
    }
    m_cx = cx;  m_cy = cy;                             // +0x0C / +0x10
    m_type = type;                                     // +0x40
    m_player = player;                                 // +0x44
    m_dead = false;                                    // +0x2C
    m_wreck = false;  m_wreckTimer = 0;  m_wreckBlasts = -1;  m_wreckBlown = false;
    m_airborne = d->airborne;                          // +0x4B
    m_x = cx * 32 + 16;                                // +0x14
    m_y = cy * 32 + 16;                                // +0x18
    m_maxHp = m_hp = d->hp;                            // +0x30 / +0x34
    m_hpBarScale = d->airborne ? 20 : 16;              // original +0x38
    m_idleTimer = 240 + RandN(900);                    // +0x8C
    m_hitTimer = 0;                                    // +0x5C
    m_parent = NULL;                                   // +0x68

    // graphics / weapon part (+0x04); fails when the kind is -1
    m_hasGfx = d->kind >= 0;
    m_gfxFramesPerSeg = d->dirs;                       // gfx +0x50
    m_gfxSeg = 0;                                      // gfx +0x94..
    m_gfxDir = 15 % d->dirs;                           // gfx +0x6C
    m_gfxKind = d->kind;                               // gfx +0x54
    m_gfxFire = d->fire;                               // gfx +0x58
    m_gfxOffX = 0;                                     // gfx +0x5C
    m_gfxOffY = d->offY;                               // gfx +0x60
    m_rangeMin = d->rangeMin;  m_rangeMax = d->rangeMax;
    m_spread = d->spread;      m_shots = d->shots;
    m_projKind = d->projKind;  m_projValue = d->projValue; // gfx +0x34 / +0x38
    m_reloadBase = m_reloadTimer = d->reload;
    m_reloadSpread = d->reloadSpread;
    m_fireSound = d->sound;
    m_wState = 0;
    m_desiredDir = m_gfxDir;
    m_rotTimer = m_rotDelay = 4;                       // gfx +0x74 / +0x78
    m_target.kind = 0;
    m_attack.kind = 0;                                 // +0x7C attack order target (id in the original)
    m_chaseDone = false;
    m_chaseWait = 0;
    m_attackForce = false;
    m_attackSticky = false;
    m_cmds.clear();
    m_engGuard = NULL;  m_guardTimer = 0;  m_repairAnnounceReady = true;
    m_blinkOn = false;  m_blinkTimer = m_blinkPhase = m_blinkCount = 0;
    m_searchTimer = 30;                                // gfx +0x80
    m_aimX = m_aimY = 0;
    m_seqIdx = 0;
    m_seqCount = d->seqCount + 1;
    m_seq[0].seg = 0; m_seq[0].flash = -1; m_seq[0].shot = -1; m_seq[0].flag = 1;
    for (int i = 0; i < d->seqCount; ++i) m_seq[i + 1] = d->seq[i];
    m_stepTimer = 0;
    m_stepDelay = d->stepDelay;                        // gfx +0x210
    m_firing = false;

    // body part (+0x08); fails for the turrets
    m_hasBody = d->chassis >= 0;
    m_bodyKind = d->chassis;                           // body +0x1C
    m_bodyDirs = d->bodyDirs;                          // body +0x08
    m_bodyDir = 8 % (d->bodyDirs ? d->bodyDirs : 1);   // body +0x30 (east)
    m_bodyAnim = 0;                                    // body +0x44
    m_bodyAnims = d->anims;                            // body +0x48
    m_bodyAnimDelay = d->animDelay;                    // body +0x50
    m_bodySpeed = d->speed;                            // body +0x18
    m_bodyOffY = d->bodyOffY;                          // body +0x2C
    m_bodyDesiredDir = m_bodyDir;                      // body +0x34
    m_bodyRotTimer = m_bodyRotDelay = d->airborne ? 0 : 4;   // body +0x38 / +0x3C
    m_bodyAnimTimer = m_bodyAnimDelay;                 // body +0x4C
    m_id = 0;                                          // +0x3C, set by CreateUnitObject
    m_selected[0] = m_selected[1] = m_selected[2] = false;   // +0x48
    m_order = 0;                                       // body +0xE0
    m_targetX = m_x;  m_targetY = m_y;                 // body +0x5C / +0x60
    m_nextCx = cx;    m_nextCy = cy;                   // body +0x6C / +0x70
    m_repathTimer = 0;                                 // body +0x80
    m_moveAcc = 0;  m_waitTimer = 0;
    // the engineer weapon (+0x104): ready +0x108 = 1
    // kind +0x130 = 0x15, value +0x134 = 1, spread +0x11C = 1, reload +0x124 = 10
    m_engAction = ENG_NONE;  m_engX = m_engY = 0;  m_engTarget = NULL;
    m_engKind = 0x15;  m_engState = 0;  m_engTimer = 0;
    m_engShots = 0;  m_engIdle = 0;  m_engOnSite = false;
    m_hoverFrame = 0;  m_hoverTimer = 0;               // body +0x40 / +0x54
    // the chase range +0x154 - 5 for the anti-air units (+0x4C)
    // else the middle of the gun range (gfx +0x18 + +0x1C) / 2; none or 0 -> 1.
    // Type 0x2E gets 1.
    m_chaseRange = 1;
    if (m_hasGfx) m_chaseRange = IsAntiAirType(m_type) ? 5 : (m_rangeMin + m_rangeMax) / 2;
    if (m_chaseRange == 0 || m_type == 0x2E) m_chaseRange = 1;
    // +0x84 = rand() & 0xFFFF (NOT copied: out of the table until the
    // first step wraps it; the start is kept inside the 42 entries here)
    m_bob = RandN(42);
    if (!m_hasGfx && !m_hasBody) return false;
    return true;
}

// ---------------------------------------------------------------------------
//  The target reference. The original keeps an object id (+0x7C) and looks it
//  up each time; here the list slot, checked to be still alive.
// ---------------------------------------------------------------------------
static CBuilding* TargetBuilding(const CMobileUnit::Target& t)
{
    if (t.kind != 2) return NULL;
    CBuilding* b = GetBuilding(t.player, t.slot);
    return (b && !b->m_destroyed && b->m_hp > 0) ? b : NULL;
}

static CMobileUnit* TargetUnit(const CMobileUnit::Target& t)
{
    if (t.kind != 1 || (unsigned)t.player >= 3 || (unsigned)t.slot >= MAX_UNITS) return NULL;
    CMobileUnit* u = g_units[t.player][t.slot];
    return (u && !u->m_dead && u->m_hp > 0) ? u : NULL;
}

static bool ProjectileCanHitBuilding(int kind)
{
    // Impact handles 1, 10 and 31 as direct object hits
    // SplashDamage is what can damage a building footprint.
    return kind != 1 && kind != 10 && kind != 31;
}

// NOT original: target ranks of the ground guns (lower = shot first)
enum { TC_UNIT = 0, TC_TURRET = 1, TC_BUILDING = 2, TC_NONE = 99 };
static int TargetClass(const CMobileUnit::Target& t);

bool CMobileUnit::TargetPos(int& x, int& y) const
{
    if (CBuilding* b = TargetBuilding(m_target)) {     // centre of the footprint
        x = b->m_cx * 32 + b->m_w * 16;
        y = b->m_cy * 32 + b->m_h * 16;
        return true;
    }
    if (CMobileUnit* u = TargetUnit(m_target)) {       // + air height (no air units yet)
        x = u->m_x;
        y = u->m_y;
        return true;
    }
    if (m_target.kind == 4) {                          // an aircraft, its nose
        CAircraft* a = AircraftAt(m_target.player, m_target.slot);   // at flying height
        if (a && a->m_hp > 0) {                        // (alive check)
            x = a->AimX();
            y = a->AimY();
            return true;
        }
    }
    return false;
}

// ===========================================================================
// (ground) / (anti-air)
//  The original scans the occupancy grid in distance rings min..max (table
// ) and takes the first enemy unit, else an enemy building
//  preferring class 3 or 6. Functional equivalent over the lists
//  with the ring as the whole-cell Euclidean distance. The current target is
//  kept when it is still in range. Anti-air units never pick buildings: their
//  missiles (kind 1) can only damage their target object.
// ===========================================================================
bool CMobileUnit::Search()
{
    if ((unsigned)m_player >= MAX_PLAYERS) return false;
    int minD2 = m_rangeMin * m_rangeMin, maxD2 = m_rangeMax * m_rangeMax;
    if (maxD2 == 1) maxD2 = 2;                         // range 1 reaches diagonals
    auto inRange = [&](int cx, int cy) {
        int dx = cx - m_cx, dy = cy - m_cy, d2 = dx * dx + dy * dy;
        return d2 >= minD2 && d2 <= maxD2;
    };

    // NOT original: ground guns rank targets - mobile units, then turrets /
    // sentries, then buildings (FindPriorityTarget); a forced attack ignores it
    const bool ranked = !IsAntiAirType(m_type) && !m_airborne;
    if (m_attack.kind) {                               // +0x7C attack order
        const Target keep = m_target;
        m_target = m_attack;
        int tx, ty;
        if (TargetPos(tx, ty) && inRange(tx / 32, ty / 32) &&
            !(m_target.kind == 2 && !ProjectileCanHitBuilding(m_projKind))) {
            if (!m_attackForce && !m_attackSticky) m_attack.kind = 0;   // reached: the gun keeps it as its target
            if (ranked && !m_attackForce) {
                Target better;  int cls;
                if (FindPriorityTarget(TargetClass(m_target), better, cls)) m_target = better;
            }
            return true;
        }
        if (!TargetPos(tx, ty)) m_attack.kind = 0;     // the target is gone
        m_target = keep;
    }
    if (m_target.kind && m_target.kind != 4) {         // keep the current one (aircraft: below)
        int tx, ty;
        if (TargetPos(tx, ty) && inRange(tx / 32, ty / 32) &&
            !(m_target.kind == 2 && !ProjectileCanHitBuilding(m_projKind))) {
            if (ranked) {                              // unless something more urgent is in range
                Target better;  int cls;
                if (FindPriorityTarget(TargetClass(m_target), better, cls)) m_target = better;
            }
            return true;
        }
    }
    // picks the search by two flags set in Init
    //   +0x4C anti-air (types 1, 2, 3, 0x2A, 0x6E): aircraft, then
    //         flying units on the air grid
    //   +0x4B flying (the advancer 0x28): enemy objects of id subtype 5 on the
    //         ground grid  - subtype 5 is only given to
    //         the anti-air units 1, 2, 3 and 0x2A - then flying units
    //   else: ground units, then buildings
    const bool antiAir = IsAntiAirType(m_type);
    if (antiAir) {                                     // the aircraft first
        const bool cur = m_target.kind == 4;
        int ap, as;
        if (FindAircraftTarget(m_x, m_y, m_rangeMin, m_rangeMax, m_player,
                               cur ? m_target.player : -1, cur ? m_target.slot : -1, ap, as)) {
            m_target.kind = 4; m_target.player = ap; m_target.slot = as;
            return true;
        }
    }
    // one pass over the enemy units: flying ones, or ground ones (only the
    // anti-air types, subtype 5, for the advancer's)
    auto unitPass = [&](bool air, bool onlySubtype5) {
        for (int owner = 0; owner < MAX_PLAYERS; ++owner) {
            if (owner == m_player) continue;
            for (int i = 0; i < g_unitCount[owner]; ++i) {
                CMobileUnit* u = g_units[owner][i];
                if (!u || u->m_dead || u->m_hp <= 0 || u->m_airborne != air) continue;
                if (onlySubtype5 && !(u->m_type == 1 || u->m_type == 2 || u->m_type == 3 || u->m_type == 0x2A))
                    continue;
                if (!inRange(u->m_x / 32, u->m_y / 32)) continue;
                m_target.kind = 1; m_target.player = owner; m_target.slot = i;
                return true;
            }
        }
        return false;
    };
    if (antiAir) {
        if (unitPass(true, false)) return true;
        m_target.kind = 0;
        return false;
    }
    if (m_airborne) {                                  // then
        if (unitPass(false, true) || unitPass(true, false)) return true;
        m_target.kind = 0;
        return false;
    }
    // ground units, then buildings (preferring class 3 or 6); here
    // ranked mobile units > turrets / sentries > other buildings
    Target t;  int cls;
    if (FindPriorityTarget(TC_NONE, t, cls)) { m_target = t; return true; }
    m_target.kind = 0;
    return false;
}

// NOT original: the target ranks of the ground guns
static bool IsTurretType(int type) { return type >= 0x6D && type <= 0x71; }
static bool IsSentryBuilding(int type) { return type >= 0x19 && type <= 0x1D; }

static int TargetClass(const CMobileUnit::Target& t)
{
    if (t.kind == 1) {
        const CMobileUnit* u = TargetUnit(t);
        if (!u) return TC_NONE;
        return IsTurretType(u->m_type) ? TC_TURRET : TC_UNIT;
    }
    if (t.kind == 2) {
        const CBuilding* b = TargetBuilding(t);
        if (!b) return TC_NONE;
        return IsSentryBuilding(b->m_type) ? TC_TURRET : TC_BUILDING;
    }
    if (t.kind == 4) return TC_UNIT;
    return TC_NONE;
}

// the best enemy in gun range with a rank below `belowClass` (TC_UNIT first)
bool CMobileUnit::FindPriorityTarget(int belowClass, Target& out, int& outClass) const
{
    if ((unsigned)m_player >= MAX_PLAYERS || belowClass <= TC_UNIT) return false;
    const int minD2 = m_rangeMin * m_rangeMin, maxD2 = m_rangeMax == 1 ? 2 : m_rangeMax * m_rangeMax;  // range 1 reaches diagonals
    auto inRange = [&](int cx, int cy) {
        int dx = cx - m_cx, dy = cy - m_cy, d2 = dx * dx + dy * dy;
        return d2 >= minD2 && d2 <= maxD2;
    };
    int bestCls = TC_NONE;
    bool bestPri = false;
    for (int owner = 0; owner < MAX_PLAYERS; ++owner) {
        if (owner == m_player) continue;
        for (int i = 0; i < g_unitCount[owner]; ++i) {
            const CMobileUnit* u = g_units[owner][i];
            if (!u || u->m_dead || u->m_hp <= 0 || u->m_airborne) continue;
            const int c = IsTurretType(u->m_type) ? TC_TURRET : TC_UNIT;
            if (c >= belowClass || c >= bestCls) continue;
            if (!inRange(u->m_x / 32, u->m_y / 32)) continue;
            out.kind = 1; out.player = owner; out.slot = i;
            bestCls = c;  bestPri = false;
            if (c == TC_UNIT) { outClass = c; return true; }
        }
    }
    if (ProjectileCanHitBuilding(m_projKind))
        for (int owner = 0; owner < MAX_PLAYERS; ++owner) {
            if (owner == m_player) continue;
            for (int i = 0; i < g_buildingCount[owner]; ++i) {
                const CBuilding* b = g_buildings[owner][i];
                if (!b || b->m_destroyed || b->m_hp <= 0) continue;
                const int c = IsSentryBuilding(b->m_type) ? TC_TURRET : TC_BUILDING;
                const bool pri = b->m_kind == 3 || b->m_kind == 6;
                if (c >= belowClass || c > bestCls || (c == bestCls && (bestPri || !pri))) continue;
                bool hit = false;                      // any cell of the footprint
                for (int y = 0; y < b->m_h && !hit; ++y)
                    for (int x = 0; x < b->m_w && !hit; ++x)
                        hit = inRange(b->m_cx + x, b->m_cy + y);
                if (!hit) continue;
                out.kind = 2; out.player = owner; out.slot = i;
                bestCls = c;  bestPri = pri;
            }
        }
    outClass = bestCls;
    return bestCls < belowClass;
}

// ===========================================================================
// aim: the desired direction toward the target, then one rotation
//  step every +0x78 (4) ticks
// ===========================================================================
void CMobileUnit::Aim()
{
    if (m_wState != 0 && m_target.kind) {
        int tx, ty;
        CMobileUnit* air = TargetUnit(m_target);
        if (air && !air->m_airborne) air = NULL;
        if (air && TargetPos(tx, ty)) {
            // a flying unit (+0x4B). h = bob [+0x84] + flying
            // height +0x88; the turn aims at half of it (y + h / 2), the shot
            // (+0x88) at the full height (y + h)
            const int h = AirBob(air->m_bob) + AIR_HEIGHT;
            m_aimX = tx;  m_aimY = ty + h;
            m_desiredDir = GetDir(m_x + m_gfxOffX, m_y + m_gfxOffY, tx, ty + h / 2, m_gfxFramesPerSeg);
        } else if (TargetPos(tx, ty)) {
            m_aimX = tx;  m_aimY = ty;                 // +0x84 / +0x88
            m_desiredDir = GetDir(m_x + m_gfxOffX, m_y + m_gfxOffY, tx, ty, m_gfxFramesPerSeg);
        } else
            m_target.kind = 0;
    }
    if (--m_rotTimer <= 0) {
        m_rotTimer = m_rotDelay;
        RotateStep(m_gfxDir, m_desiredDir, m_gfxFramesPerSeg);
    }
}

// ===========================================================================
// graphics tick: reload, aim, then the weapon state
// ===========================================================================
void CMobileUnit::GfxStep()
{
    if (m_reloadTimer > 2 * m_reloadBase) m_reloadTimer = m_reloadBase;
    if (m_reloadTimer > 0) --m_reloadTimer;
    if (m_wState == 6 && m_reloadTimer <= 0) {
        m_reloadTimer = 0;
        m_wState = 0;
    }
    Aim();

    switch (m_wState) {
    case 0:                                            // search every 30 ticks
        if (--m_searchTimer <= 0) {
            m_searchTimer = 30;
            if (Search()) {
                m_reloadTimer = RandN(m_reloadSpread) + m_reloadBase - m_reloadSpread / 2;
                m_searchTimer = 0;
                m_wState = 3;
            }
        }
        break;
    case 3:                                            // turn until on target
        if (!m_target.kind) { m_wState = 0; break; }
        if (m_gfxDir == m_desiredDir) {
            m_wState = 4;
            m_stepTimer = 0;
        }
        break;
    case 4:                                            // the firing sequence
        m_firing = true;
        if (m_seqCount > 1 && --m_stepTimer < 0) {
            m_stepTimer = m_stepDelay;
            if (++m_seqIdx >= m_seqCount) m_seqIdx = 0;
            if (m_seqIdx == 0) {
                m_firing = false;
                m_wState = 6;
            } else if (m_seq[m_seqIdx].shot != -1)
                Fire(m_seq[m_seqIdx].shot);
        }
        break;
    }
}

// ===========================================================================
// object tick
// ===========================================================================
bool CMobileUnit::Update()
{
    for (int t = 0; t < g_ticks && (m_smoothX || m_smoothY); ++t) {     // glide to the real position
        m_smoothX *= 0.9f;  m_smoothY *= 0.9f;
        if (fabsf(m_smoothX) < 1 && fabsf(m_smoothY) < 1) m_smoothX = m_smoothY = 0;
    }
    // the NAB (0x2E) blows itself up (+0x34 = 0) as soon as its
    // attack target (+0x7C) holds one of the 3 x 3 cells around it in the
    // position grid (body +0x154 = 1 every tick, not reconstructed)
    if (m_type == 0x2E && !m_dead && m_attack.kind) {
        const int ux = m_x >> 5, uy = m_y >> 5;
        bool inReach = false;
        if (CMobileUnit* t = TargetUnit(m_attack)) {
            inReach = abs((t->m_x >> 5) - ux) <= 1 && abs((t->m_y >> 5) - uy) <= 1;
        } else if (CBuilding* b = TargetBuilding(m_attack)) {
            for (int dy = -1; dy <= 1 && !inReach; ++dy)
                for (int dx = -1; dx <= 1 && !inReach; ++dx)
                    inReach = b->Covers(ux + dx, uy + dy);
        }
        if (inReach) m_hp = 0;
    }
    if (m_dead) {
        if (!m_wreck) return false;
        // the hull blocks its cell (0xFFFFFD
        // the air grid for +0x4B), then
        const int c = (m_x >> 5) * MAP_MAX + (m_y >> 5);   // grids are x-major
        (m_airborne ? g_gridAir0 : g_gridGround1)[c] = 0xFFFFFD;
        if (WreckStep()) return true;
        if ((m_airborne ? g_gridAir0 : g_gridGround1)[c] == 0xFFFFFD)
            (m_airborne ? g_gridAir0 : g_gridGround1)[c] = 0;   // NOT original: frees the cell here
        return false;
    }
    // the blink: every 5 ticks the phase toggles, 8 toggles in all
    // (NOT verified for units: the same counter as the building's)
    for (int t = 0; t < g_ticks && m_blinkOn; ++t)
        if (--m_blinkTimer <= 0) {
            m_blinkPhase = !m_blinkPhase;
            m_blinkTimer = 5;
            if (--m_blinkCount <= 0) m_blinkOn = false;
        }
    if (m_hitTimer > 0) m_hitTimer -= g_ticks;
    if (m_hp <= 0 && g_remoteSim && !m_netKill && !m_dead) m_hp = 1;    // only the server kills
    if (m_hp <= 0) ReleaseCells(this);
    if (m_type >= 0x6D && m_type <= 0x71) {            // NOT original: the sentry's destroy path
        CBuilding* b = TurretParent(this);             // isn't decoded; its turret goes with it
        if (!b || b->m_hp <= 0 || b->m_destroyed) { m_dead = true; return false; }
    }
    if (m_hp <= 0) {                                   // +0x34 <= +0x38 (taken as false)
        m_dead = true;                                 // +0x2C
        return Die();
    }
    if (m_airborne)                                    // the hover bob steps on every
        for (int t = 0; t < g_ticks && t < TICK_RING; ++t)   // tick of the ring divisible by 4
            if (g_tickRing[t] % 4 == 0 && ++m_bob > 41) m_bob = 0;
    for (int t = 0; t < g_ticks; ++t) {
        if (m_hasGfx) {
            GfxStep();
            if (--m_idleTimer <= 0) {                  // look around while idle
                m_idleTimer = 240 + RandN(900);
                if (m_wState == 0 && !m_target.kind && !m_order)
                    m_desiredDir = RandN(m_gfxFramesPerSeg);
            }
        }
        if (m_hasBody) {
            // an idle body runs the chase step every tick (a moving one at
            // each repath, BodyStep), so a unit with an attack target (+0x7C) that
            // stands out of range sets off again
            // NOT original: a failed search waits (m_chaseWait) instead of running every tick
            if (!m_cmds.empty()) CommandStep();        // NOT original: the player's command list
            if (m_chaseWait > 0) --m_chaseWait;
            else if (m_attack.kind && !m_order && !g_remoteSim) ChaseAttackTarget();   // client: moves come from the server
            if (m_type == 0x28) EngineerStep();
            s_air = m_airborne;                        // the air grids for aircraft
            BodyStep();
            s_air = false;
        }
    }
    return true;
}

// ===========================================================================
// Fire(x, y, tx, ty, target, dir, shot, count) on the weapon part
//  (gfx +0x08; its fields are the gfx offsets - 8). For each of the +0x30 shots:
//  the target point moves by rand(spread) on each axis (random sign), then
//  `count` (the sequence entry's flag) projectiles are made
//  Init) and registered
// with the target id. With a muzzle offset index the start point is
//  the gun position minus the muzzle offset g_unitPo1[kind][shot + n][dir] (projectile
//  n of the `count` comes from the next muzzle - the twin barrels) and the target
//  moves by g_unitPo2[kind][dir] - that offset. The gun position is the object's
//  position + gfx +0x3C / +0x40 (the graphics offset). Then the turret's sound
//  (by type: 11..15). Skipped on a network client.
// ===========================================================================
void CMobileUnit::Fire(int shot)
{
    int gx = m_x + m_gfxOffX, gy = m_y + m_gfxOffY;
    int dir = m_gfxDir;
    for (int i = 0; i < m_shots; ++i) {
        int tx = m_aimX, ty = m_aimY;
        tx += (RandN(2) == 1) ? RandN(m_spread) : -RandN(m_spread);
        ty += (RandN(2) == 1) ? RandN(m_spread) : -RandN(m_spread);
        int count = m_seq[m_seqIdx].flag;
        for (int c = 0; c < count; ++c) {
            int sx = gx, sy = gy, ex = tx, ey = ty;
            const int muzzle = shot + c;               // each projectile from the next muzzle
            if (shot != -1 && (size_t)m_gfxKind < UNIT_KINDS &&
                (DWORD)muzzle < g_unitPo1Count[m_gfxKind]) {
                const short* m1 = g_unitPo1[m_gfxKind] + muzzle * 64 + dir * 2;
                const short* m2 = g_unitPo2[m_gfxKind] + dir * 2;
                sx = gx - m1[0];          sy = gy - m1[1];
                ex = tx + m2[0] - m1[0];  ey = ty + m2[1] - m1[1];
            }
            CProjectile* p = new CProjectile;
            p->Init(m_projKind, m_projValue, sx, sy, ex, ey, m_player);
            AddProjectile(p, m_target.kind, m_target.player, m_target.slot);
        }
    }
    if (m_fireSound >= 0)
        g_Sound.Play(m_fireSound, m_x, m_y, true);     // (slot, x, y, 1, 0)
}

// ---------------------------------------------------------------------------
//  The sentry building a turret belongs to (+0x68 holds its id, looked up with
// ). Here the pointer, checked to be still in the building lists.
// ---------------------------------------------------------------------------
void SetTurretParent(CMobileUnit* u, CBuilding* b)
{
    if (u) u->m_parent = b;
}

CBuilding* TurretParent(const CMobileUnit* u)
{
    if (!u || !u->m_parent) return NULL;
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i)
            if (g_buildings[p][i] == u->m_parent) return u->m_parent;
    return NULL;
}

// ===========================================================================
//  Movement (body part)
//
// body tick: the current order is the head of the queue (+0xC4
//  copied, type into +0xE0); 0 = idle, else
// runs it. A move order (type 1) sets the
//  pixel target +0x5C/+0x60 (a cell centre) and the repath timer +0x80 = 0.
//
// steps = speed table [+0x18][tick phase] per tick
//    - no pixel line left (+0xA0 == 0): at the target -> the order is done
// (pops it); else every 7th time (--+0x80 < 0, reset 6) the
//      pathfinder fills the distance field (fails
//      clears the queue), then picks the next cell (+0x6C/+0x70)
//      reserves it in the ground grid and builds the pixel line to its
//      centre (into +0x98).
//    - desired direction +0x34 = GetDir(position, next cell centre, +0x08);
// turns +0x30 one step every +0x3C ticks (and points an idle gun
//      the same way); the unit only moves while its direction is
//      within 4 steps of the desired one.
//    one step: clear the old cell in the position grid, take the
//      first point of the line, write the id into the new cell.
//    dust for chassis <= 2 on high detail (not reconstructed).
//  Then the track animation: every +0x50 ticks while the
//  direction is right and the unit isn't at its target, frame +0x44 + 1.
//
//  Paths: a wave over the stamp grid from the target
//  to the unit, orthogonal neighbours first, then the diagonals beside
//  neighbours that were not new; the path is traced back down the stamps.
//  The step heads for the path cell up to 6 ahead with a second
//  wave over the reservation grid (cells reserved by other units
//  block it), and takes the first cell of that local way; if that fails the
//  target moves to the first cell of the ring table around it that the unit
//  can reach (flood), else the unit stops.
//  The position and reservation grids are rebuilt from the layers and the
//  units once a game second (RebuildUnitGrids).
//  NOT original: the waves stamp a separate grid (s_waveGrid) instead of the
//  reservation / position grids themselves (the ids here are small numbers).
// ===========================================================================
static BYTE s_block[MAP_MAX * MAP_MAX];                // NOT original: terrain + buildings
static inline int Cell(int cx, int cy) { return cx * MAP_MAX + cy; }    // grids are x-major

static void BuildBlockMap()
{
    for (int x = 0; x < MAP_MAX; ++x)
        for (int y = 0; y < MAP_MAX; ++y)
            s_block[Cell(x, y)] = (x >= g_mapW || y >= g_mapH || g_Map.m_ground[x][y] != 0) ? 1 : 0;
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i) {
            CBuilding* b = g_buildings[p][i];
            if (!b) continue;                          // a ruin holds its cells until
            for (int x = b->m_cx; x < b->m_cx + b->m_w; ++x)
                for (int y = b->m_cy; y < b->m_cy + b->m_h; ++y)
                    if ((unsigned)x < MAP_MAX && (unsigned)y < MAP_MAX && b->Covers(x, y))
                        s_block[Cell(x, y)] = 1;       // mask cells (+0x98), as
            // a new factory unit leaves the masked cells on a straight line
            // (order type 2, OrderDriveOut), so no exit lane is opened here
        }
}

// The unit being stepped flies (+0x4B):
// then use the air layer (map +0x180CC) and the air grids
// (positions / reservations) instead of the ground ones.
static inline DWORD* PosG() { return s_air ? g_gridAir0 : g_gridGround1; }
static inline DWORD* ResG() { return s_air ? g_gridAir1 : g_gridGround2; }

static bool Blocked(int cx, int cy)
{
    if ((unsigned)cx >= (unsigned)g_mapW || (unsigned)cy >= (unsigned)g_mapH) return true;
    return s_air ? g_Map.m_air[cx][cy] != 0 : s_block[Cell(cx, cy)] != 0;
}

// ---------------------------------------------------------------------------
// The stamp grid (128 x 128, x-major) and its counter G.
// resets it: G = 1, passable cells 0, terrain and building cells
// 0xFFFFFD. A search writes stamps >= G, so every cell < G counts as unvisited;
// afterwards G moves past the last stamp and nothing needs clearing.
// ---------------------------------------------------------------------------
static DWORD s_pathGrid[MAP_MAX * MAP_MAX];
static DWORD s_pathG = 0x200000;                       // (forces a reset first)
static int   s_pathGridMapW = -1, s_pathGridMapH = -1;

static void ResetPathGrid()
{
    BuildBlockMap();
    if (!s_air)
        for (int c = 0; c < MAP_MAX * MAP_MAX; ++c) s_pathGrid[c] = s_block[c] ? 0xFFFFFD : 0;
    else {
        // (air): the air layer, then every flying unit with a body
        // (+0x4B, +0x08) writes its id into its cell - other aircraft block the wave
        for (int x = 0; x < MAP_MAX; ++x)
            for (int y = 0; y < MAP_MAX; ++y)
                s_pathGrid[Cell(x, y)] = (x >= g_mapW || y >= g_mapH || g_Map.m_air[x][y]) ? 0xFFFFFD : 0;
        for (int p = 0; p < 3; ++p)
            for (int i = 0; i < g_unitCount[p]; ++i) {
                const CMobileUnit* u = g_units[p][i];
                if (u && u->m_airborne && u->m_hasBody && !u->m_dead)
                    s_pathGrid[Cell(u->m_x >> 5, u->m_y >> 5)] = 0xFFFFFC;
            }
    }
    s_pathG = 1;
    s_pathGridMapW = g_mapW;  s_pathGridMapH = g_mapH;
}

// Path(x, y, air, trim): a wave from the target cell (+0x5C/+0x60)
// over s_pathGrid until it reaches (x, y); then the path is traced back from
// (x, y) to the target down the stamps. body +0x88 / +0x8C get the cells,
// start cell first. The last `trim` cells are dropped (attack range).
bool CMobileUnit::PathField(int trim)
{
    m_path.clear();
    // NOT original: the grid is rebuilt on every search so new buildings count
    // (the original stamps buildings into it when they are placed)
    ResetPathGrid();
    if (s_pathG > 0x1FFFFF) ResetPathGrid();
    const DWORD G = s_pathG;
    int tx = m_targetX >> 5, ty = m_targetY >> 5;
    int sx = m_x >> 5, sy = m_y >> 5;
    if ((unsigned)tx >= (unsigned)g_mapW || (unsigned)ty >= (unsigned)g_mapH) return false;
    const int tc = Cell(tx, ty), sc = Cell(sx, sy);
    const DWORD saveT = s_pathGrid[tc], saveS = s_pathGrid[sc];
    s_pathGrid[tc] = G;
    s_pathGrid[sc] = 0;

    static POINT bufA[0x4000 + 8], bufB[0x4000 + 8];
    POINT* cur = bufA; POINT* nxt = bufB;
    int nCur = 1, nNxt;
    cur[0].x = tx; cur[0].y = ty;
    DWORD stamp = G + 2;                               // ebx
    bool found = false;
    auto edge = [](int x, int y) { return x < 0 || y < 0 || x >= MAP_MAX || y >= MAP_MAX; };
    while (!found) {
        nNxt = 0;
        for (int i = 0; i < nCur && !found; ++i) {
            int x = cur[i].x, y = cur[i].y;
            if (x == sx && y == sy) { found = true; break; }
            int flags = 0;
            // orthogonal W, E, N, S; a flag bit is set when that neighbour was
            // stamped now, and then the diagonal beside it is left to the next wave
            auto visit = [&](int nx, int ny, int bit) {
                if (edge(nx, ny)) return;
                DWORD& g = s_pathGrid[Cell(nx, ny)];
                if (g < G) { g = stamp; nxt[nNxt].x = nx; nxt[nNxt].y = ny; ++nNxt; flags |= bit; }
            };
            visit(x - 1, y, 1);
            visit(x + 1, y, 2);
            visit(x, y - 1, 4);
            visit(x, y + 1, 8);
            ++stamp;                                   // every cell: diagonals one later
            if (!(flags & 9)) visit(x - 1, y + 1, 0);  // SW
            if (!(flags & 0xA)) visit(x + 1, y + 1, 0);// SE
            if (!(flags & 6)) visit(x + 1, y - 1, 0);  // NE
            if (!(flags & 5)) visit(x - 1, y - 1, 0);  // NW
            if (nNxt * 2 > 0x4000) break;
        }
        if (found) break;
        stamp += 2;
        if (nNxt == 0 || nNxt * 2 > 0x4000 || stamp > G + 8000) break;
        std::swap(cur, nxt);  nCur = nNxt;
    }

    bool ok = false;
    if (found) {
        // trace from the start: the neighbour with the smallest stamp >= G that is
        // below the current one, (x-1,y-1) (x,y-1) (x+1,y-1) (x-1,y) (x+1,y)
        // (x-1,y+1) (x,y+1) (x+1,y+1), earlier wins ties
        static const int ox[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
        static const int oy[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
        int x = sx, y = sy;
        DWORD here = s_pathGrid[sc];
        POINT p0 = { x, y };  m_path.push_back(p0);
        for (int step = 0; step < 1000; ++step) {
            if (x == tx && y == ty) { ok = true; break; }
            int bx = 0, by = 0;  DWORD best = here;  bool any = false;
            for (int k = 0; k < 8; ++k) {
                int nx = x + ox[k], ny = y + oy[k];
                if (edge(nx, ny)) continue;
                DWORD v = s_pathGrid[Cell(nx, ny)];
                if (v >= G && v < best && v < 0xFFFFFD) { best = v; bx = nx; by = ny; any = true; }
            }
            if (!any) break;                           // (0,0): fail
            x = bx; y = by; here = best;
            POINT p = { x, y };  m_path.push_back(p);
        }
        if (!ok) m_path.clear();
        for (int i = 0; i < trim && m_path.size() > 1; ++i) m_path.pop_back();
    }
    s_pathGrid[tc] = saveT;
    s_pathGrid[sc] = saveS;
    s_pathG = stamp + 3;
    return ok;
}

// free for the local wave and the flood: no unit
// holds the cell in the reservation grid and it isn't terrain or a building
// (the original keeps both: value < counter)
static inline bool ResFree(int cx, int cy)
{
    return !Blocked(cx, cy) && ResG()[Cell(cx, cy)] == 0;
}

// NOT original: the stamps of the local wave, the flood and the chase search.
// The original writes them into (counter) or
// (counter); every cell below the counter counts as unvisited.
static DWORD s_waveGrid[MAP_MAX * MAP_MAX];
static DWORD s_waveG = 0x200000;

static void WaveReset()                                // as when the counter passes 0x1FFFFF
{
    if (s_waveG <= 0x1FFFFF) return;
    memset(s_waveGrid, 0, sizeof s_waveGrid);
    s_waveG = 1;
}

// StepToward(x, y, air): the next cell (+0x6C/+0x70).
//  - the waypoint w is the path cell min(count - 1, 6) ahead; none, or the
//    unit's own cell -> false.
//  another unit stands on w (position grid) -> false.
//  - w next to the unit: free in both grids -> it is the next cell; else the
//    target becomes the position -> false.
//  otherwise a wave from w to the unit over the cells no other
//    unit has reserved. The diagonal corners of the unit's cell are closed
//    where another unit is moving across them (reserved on one side, standing
//    on the other). Orthogonal neighbours first, the diagonals only beside
//    neighbours that weren't new; stamps grow by one per cell, by two per wave;
//    at most 0x4000 queued ints and 0x1F40 stamps. The way back from the unit
//    down the stamps gives the next cell (the rest goes to +0xB0, unused here).
//  The air version isn't decoded: aircraft use the same with the
//  air grids.
bool CMobileUnit::StepToward()
{
    int n = (int)m_path.size() - 1;
    if (n > 6) n = 6;
    if (n <= 0) return false;
    const int sx = m_x >> 5, sy = m_y >> 5;
    const int wx = m_path[n].x, wy = m_path[n].y;
    if (wx == sx && wy == sy) return false;
    if ((unsigned)wx >= MAP_MAX || (unsigned)wy >= MAP_MAX) return false;
    DWORD* res = ResG();
    DWORD* pos = PosG();
    const DWORD o = pos[Cell(wx, wy)];
    if (o != 0 && o != (DWORD)m_id) return false;
    if (abs(wx - sx) <= 1 && abs(wy - sy) <= 1) {
        if (ResFree(wx, wy) && o == 0) { m_nextCx = wx; m_nextCy = wy; return true; }
        m_targetX = m_x;  m_targetY = m_y;
        return false;
    }

    WaveReset();
    const DWORD G = s_waveG;
    auto inGrid = [](int x, int y) { return (unsigned)x < MAP_MAX && (unsigned)y < MAP_MAX; };
    auto R = [&](int x, int y) -> DWORD { return inGrid(x, y) ? res[Cell(x, y)] : 0xFFFFFD; };
    auto P = [&](int x, int y) -> DWORD { return inGrid(x, y) ? pos[Cell(x, y)] : 0xFFFFFD; };
    // the corner (sx+dx, sy+dy) closes when a unit reserved beside
    // the unit stands on the other side of that corner
    auto crossed = [&](int dx, int dy) {
        const DWORD ra = R(sx, sy + dy), rb = R(sx + dx, sy);
        return (ra != 0 && ra == P(sx + dx, sy)) || (rb != 0 && rb == P(sx, sy + dy));
    };
    const bool closeNW = crossed(-1, -1), closeSW = crossed(-1, 1);
    const bool closeNE = crossed(1, -1),  closeSE = crossed(1, 1);
    auto isFree = [&](int x, int y) -> bool {
        if (!inGrid(x, y) || s_waveGrid[Cell(x, y)] >= G) return false;
        if (x == sx && y == sy) return true;                             // opened
        if (x == sx - 1 && y == sy - 1 && closeNW) return false;
        if (x == sx - 1 && y == sy + 1 && closeSW) return false;
        if (x == sx + 1 && y == sy - 1 && closeNE) return false;
        if (x == sx + 1 && y == sy + 1 && closeSE) return false;
        return ResFree(x, y);
    };
    s_waveGrid[Cell(wx, wy)] = G;

    static POINT bufA[0x2000 + 16], bufB[0x2000 + 16];
    POINT* cur = bufA; POINT* nxt = bufB;
    int nCur = 1, nNxt;
    cur[0].x = wx; cur[0].y = wy;
    DWORD stamp = G + 2;                                                 // ebx
    bool found = false;
    for (;;) {
        nNxt = 0;
        for (int i = 0; i < nCur; ++i) {
            const int x = cur[i].x, y = cur[i].y;
            if (x == sx && y == sy) { found = true; break; }
            int flags = 0;
            auto visit = [&](int nx, int ny, int bit) {
                if (nNxt >= 0x2000 + 8 || !isFree(nx, ny)) return;
                s_waveGrid[Cell(nx, ny)] = stamp;
                nxt[nNxt].x = nx; nxt[nNxt].y = ny; ++nNxt;
                flags |= bit;
            };
            visit(x - 1, y, 1);
            visit(x + 1, y, 2);
            visit(x, y - 1, 4);
            visit(x, y + 1, 8);
            ++stamp;
            if (!(flags & 9))   visit(x - 1, y + 1, 0);
            if (!(flags & 0xA)) visit(x + 1, y + 1, 0);
            if (!(flags & 6))   visit(x + 1, y - 1, 0);
            if (!(flags & 5))   visit(x - 1, y - 1, 0);
        }
        if (found) break;
        stamp += 2;
        if (nNxt * 2 > 0x4000 || nNxt == 0 || stamp > G + 0x1F40) break;
        std::swap(cur, nxt);  nCur = nNxt;
    }

    bool ok = false;
    if (found) {
        // the neighbour of the unit's cell with the smallest stamp
        // >= G below its own, (x-1,y-1) (x,y-1) (x+1,y-1) (x-1,y) (x+1,y)
        // (x-1,y+1) (x,y+1) (x+1,y+1), the first one wins ties
        static const int ox[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
        static const int oy[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
        DWORD best = s_waveGrid[Cell(sx, sy)];
        int bx = 0, by = 0;
        for (int k = 0; k < 8; ++k) {
            const int nx = sx + ox[k], ny = sy + oy[k];
            if (!inGrid(nx, ny)) continue;
            const DWORD v = s_waveGrid[Cell(nx, ny)];
            if (v < best && v >= G) { best = v; bx = nx; by = ny; }
        }
        if (bx != 0 || by != 0) { m_nextCx = bx; m_nextCy = by; ok = true; }   // (0, 0): fails
    }
    s_waveG = stamp + 3;
    return ok;
}

// flood from (x, y) over the cells free in the reservation grid
// (same neighbour order and diagonal rule as the waves); every reached cell
// gets one stamp, which is returned. At most 0x4000 queued ints, 0x1F40 waves.
static DWORD FloodFree(int ux, int uy)
{
    WaveReset();
    const DWORD G = s_waveG, X = G + 1;                                   // ebp
    auto isFree = [&](int x, int y) {
        return (unsigned)x < MAP_MAX && (unsigned)y < MAP_MAX && s_waveGrid[Cell(x, y)] < G && ResFree(x, y);
    };
    static POINT bufA[0x2000 + 16], bufB[0x2000 + 16];
    POINT* cur = bufA; POINT* nxt = bufB;
    int nCur = 1, nNxt;
    cur[0].x = ux; cur[0].y = uy;
    for (int wave = 0; wave < 0x1F40 && nCur > 0; ++wave) {
        nNxt = 0;
        for (int i = 0; i < nCur; ++i) {
            const int x = cur[i].x, y = cur[i].y;
            int flags = 0;
            auto visit = [&](int nx, int ny, int bit) {
                if (nNxt >= 0x2000 + 8 || !isFree(nx, ny)) return;
                s_waveGrid[Cell(nx, ny)] = X;
                nxt[nNxt].x = nx; nxt[nNxt].y = ny; ++nNxt;
                flags |= bit;
            };
            visit(x - 1, y, 1);
            visit(x + 1, y, 2);
            visit(x, y - 1, 4);
            visit(x, y + 1, 8);
            if (!(flags & 9))   visit(x - 1, y + 1, 0);
            if (!(flags & 0xA)) visit(x + 1, y + 1, 0);
            if (!(flags & 6))   visit(x + 1, y - 1, 0);
            if (!(flags & 5))   visit(x - 1, y - 1, 0);
        }
        if (nNxt * 2 > 0x4000) break;
        std::swap(cur, nxt);  nCur = nNxt;
    }
    s_waveG = X + 3;
    return X;
}

// the way is blocked: flood from the unit, then the
// cells around the target cell in ring table order ((0, 0) first
// up to the count = ring 32): the first one the unit has reserved
// or the flood reached becomes the target (its centre, if inside the map) ->
// true; none -> false. Aircraft: (not decoded, the same here).
bool CMobileUnit::RetargetFree()
{
    const DWORD X = FloodFree(m_x >> 5, m_y >> 5);
    const int tx = m_targetX >> 5, ty = m_targetY >> 5;
    const short* ring = RingTable();
    const int cnt = RingEnd(32);
    DWORD* res = ResG();
    for (int i = 0; i + 1 < cnt; i += 2) {
        const int x = tx + ring[i], y = ty + ring[i + 1];
        if ((unsigned)x >= MAP_MAX || (unsigned)y >= MAP_MAX) continue;
        const int c = Cell(x, y);
        if (res[c] != (DWORD)m_id && s_waveGrid[c] != X) continue;
        if (x < g_mapW && y < g_mapH) { m_targetX = x * 32 + 16;  m_targetY = y * 32 + 16; }
        return true;
    }
    return false;
}

// pixel line (x0, y0) -> (x1, y1) without the start point
static void BuildLine(std::vector<POINT>& line, int x0, int y0, int x1, int y1)
{
    line.clear();
    int dx = abs(x1 - x0), dy = abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx - dy, x = x0, y = y0;
    while (x != x1 || y != y1) {
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x += sx; }
        if (e2 <  dx) { err += dx; y += sy; }
        POINT p = { x, y };
        line.push_back(p);
    }
}

// NextCell(x, y): release the reserved cell, step, else
// retarget, else the target becomes the position; reserve the
// (next) cell, drop the first path entry; true -> the pixel line to the next
// cell, false -> no line and the next cell is the current one.
bool CMobileUnit::NextCell()
{
    ResG()[Cell(m_nextCx, m_nextCy)] = 0;
    const int cx = m_x >> 5, cy = m_y >> 5;
    if (cx == (m_targetX >> 5) && cy == (m_targetY >> 5)) {   // last cell: straight to the target
        m_nextCx = cx;  m_nextCy = cy;
        ResG()[Cell(cx, cy)] = m_id;
        m_path.clear();
        BuildLine(m_line, m_x, m_y, m_targetX, m_targetY);
        return true;
    }
    bool ok = StepToward();
    if (!ok) {
        ok = RetargetFree();
        if (!ok) { m_targetX = m_x;  m_targetY = m_y; }
    }
    ResG()[Cell(m_nextCx, m_nextCy)] = m_id;
    if (!m_path.empty()) m_path.erase(m_path.begin());
    if (ok) {
        BuildLine(m_line, m_x, m_y, m_nextCx * 32 + 16, m_nextCy * 32 + 16);
        return true;
    }
    m_line.clear();
    m_waitTimer = 10 + RandN(10);      // NOT original: a stalled unit searches again only every 10..19 ticks (CPU)
    m_nextCx = cx;  m_nextCy = cy;
    return false;
}

void CMobileUnit::ClearOrder()
{
    m_order = 0;
    m_orderQueue.clear();                              // empties the queue
    m_line.clear();
    m_reverse = false;
    m_targetX = m_x;  m_targetY = m_y;
}

// SetOrder(1, x, y): the queue becomes this order; type 1
void CMobileUnit::OrderMove(int x, int y)
{
    if (!m_hasBody || m_dead) return;
    if (x < 0 || y < 0 || x >= g_mapW * 32 || y >= g_mapH * 32) return;
    m_orderQueue.clear();                              // the queue becomes this order
    m_order = 1;
    m_reverse = false;
    m_targetX = x;  m_targetY = y;                     // +0x5C / +0x60
    m_repathTimer = 0;                                 // +0x80
    m_waitTimer = 0;
}

// type 2: target +0x5C/+0x60, the line
// +0x98 cleared, +0x80 = 0, next cell +0x6C/+0x70 = the target cell and the
// pixel line straight from the position to the target
void CMobileUnit::OrderDriveOut(int x, int y)
{
    if (!m_hasBody || m_dead) return;
    if (x < 0 || y < 0 || x >= g_mapW * 32 || y >= g_mapH * 32) return;
    m_orderQueue.clear();
    m_order = 2;
    m_reverse = false;
    m_targetX = x;  m_targetY = y;
    m_repathTimer = 0;
    m_waitTimer = 0;
    m_path.clear();
    m_nextCx = x >> 5;  m_nextCy = y >> 5;
    BuildLine(m_line, m_x, m_y, x, y);
}

// NOT original: one cell straight back from the facing, without turning
bool CMobileUnit::StepBack()
{
    if (!m_hasBody || m_dead || m_airborne || m_order || !m_cmds.empty() || m_bodyDirs <= 0) return false;
    // facing rounded to 8 directions (0 = north, clockwise), then reversed
    static const int ox[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
    static const int oy[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
    const int oct = ((m_bodyDir * 8 + m_bodyDirs / 2) / m_bodyDirs + 4) % 8;
    const int cx = m_x >> 5, cy = m_y >> 5;
    const int tx = cx + ox[oct], ty = cy + oy[oct];
    s_air = false;
    BuildBlockMap();
    auto free = [&](int x, int y) {
        return !Blocked(x, y) && PosG()[Cell(x, y)] == 0 && ResG()[Cell(x, y)] == 0;
    };
    if (!free(tx, ty)) return false;
    if (ox[oct] && oy[oct] && (Blocked(tx, cy) || Blocked(cx, ty))) return false;   // no corner cutting
    OrderDriveOut(tx * 32 + 16, ty * 32 + 16);
    ResG()[Cell(tx, ty)] = m_id;
    m_reverse = true;
    return true;
}

// append; an idle unit starts it at once
void CMobileUnit::QueueMove(int x, int y)
{
    if (!m_hasBody || m_dead) return;
    if (x < 0 || y < 0 || x >= g_mapW * 32 || y >= g_mapH * 32) return;
    if (!m_order) { OrderMove(x, y); return; }
    POINT p = { x, y };
    m_orderQueue.push_back(p);
}

// one tick of the body
void CMobileUnit::BodyStep()
{
    auto rotate = [&]() {
        if (m_bodyDir == m_bodyDesiredDir) return;
        if (--m_bodyRotTimer < 0) {
            m_bodyRotTimer = m_bodyRotDelay;
            RotateStep(m_bodyDir, m_bodyDesiredDir, m_bodyDirs);
            if (m_hasGfx && m_wState == 0)             // an idle gun looks ahead
                m_desiredDir = m_bodyDesiredDir * m_gfxFramesPerSeg / m_bodyDirs;
        }
    };
    if (!m_order) return;                              // idle

    m_moveAcc += m_bodySpeed;                          // speed table
    int steps = m_moveAcc / 60;
    m_moveAcc %= 60;
    for (int s = 0; s < steps; ++s) {
        if (m_line.empty()) {
            if (m_x == m_targetX && m_y == m_targetY) {                     // pops the order
                if (m_orderQueue.empty()) { m_order = 0; m_reverse = false; break; }
                const POINT q = m_orderQueue.front();                      // the next one (type 1)
                m_orderQueue.erase(m_orderQueue.begin());
                m_order = 1;
                m_targetX = q.x;  m_targetY = q.y;
                m_repathTimer = 0;  m_waitTimer = 0;
                continue;
            }
            if (m_waitTimer > 0) { --m_waitTimer; break; }                   // NOT original: stalled, see NextCell
            if (--m_repathTimer < 0) {
                m_repathTimer = 6;
                if (m_attack.kind && !g_remoteSim) {
                    const bool air = s_air;
                    s_air = false;
                    ChaseAttackTarget();
                    s_air = air;
                    if (!m_order) break;
                }
                if (!PathField(0)) { ClearOrder(); break; }
            }
            if (!NextCell()) break;
        }
        int ncx = m_nextCx * 32 + 16, ncy = m_nextCy * 32 + 16;
        if (m_reverse) m_bodyDesiredDir = m_bodyDir;
        else if (m_x != ncx || m_y != ncy)
            m_bodyDesiredDir = GetDir(m_x, m_y, ncx, ncy, m_bodyDirs);
        rotate();
        int d = m_bodyDir;                             // within 4 steps of the desired direction?
        for (int i = 0; i < 4; ++i) RotateStep(d, m_bodyDesiredDir, m_bodyDirs);
        if (d != m_bodyDesiredDir) break;
        if (m_line.empty()) continue;
        int oc = Cell(m_x >> 5, m_y >> 5);
        if (PosG()[oc] == (DWORD)m_id) PosG()[oc] = 0;
        m_x = m_line.front().x;  m_y = m_line.front().y;
        m_line.erase(m_line.begin());
        PosG()[Cell(m_x >> 5, m_y >> 5)] = m_id;
        m_cx = m_x >> 5;  m_cy = m_y >> 5;
    }
    rotate();
    if (m_bodyDir == m_bodyDesiredDir && --m_bodyAnimTimer < 0) {
        m_bodyAnimTimer = m_bodyAnimDelay;
        if (m_x != m_targetX || m_y != m_targetY)
            if (++m_bodyAnim >= m_bodyAnims) m_bodyAnim = 0;
    }
}

// ===========================================================================
// Die (once +0x2C is set). Returns whether the
//  object stays as a burning hull.
//   - 0x2E (NAB): a kind 0x23 projectile from (x, y) to (x + 20, y + 20)
//     instead - the spreading blast of Projectile.cpp - and the unit goes.
//   - +0x90 = 0x1AE, +0x94 = -1, +0x98 = 0; the body stops (+0x5C/+0x60 =
//     the position).
//   - turrets 0x6D..0x71: their sentry building (+0x68) gets +0x74 = 0; gone.
//   4 x e_unit2 (delay 3, frames 0..0x1D, additive, type 6)
//     at (x, y + h) +- 15 (h = flying height +0x88 for +0x4B): the advancer's
//     into the air effects, the others' into with the
//     wreck flash newvrak (delay 5, 0..0x14, plain) at (x, y + 7)
//     after the second one.
//   sound 0x1B at (x, y) (not positional here).
//   by type (bytes): the gun part flies off - light (1/4/7/10/13)
//     +-(30..59) px, medium (2/5/8/11/14) +-(40..79), heavy (3/6/9/12/15,
//     41..45) +-(60..119) in x and y; class +0x265C = 2 / 2 / 3, blasts at the
//     end +0x94 = 2 / 3 / 4. For gun kinds 0..14 (gfx +0x54) a projectile kind
//     0x0F (player 0) / 0x10, value 0x28, from (x, y + gfx +0x60) to that
//     point, set +0x2680 = the gun kind (_blueboom / _grenboom).
//   - 0x28 (advancer): done, the object goes.
//   the smoke emitter (list
// ) and three craters at +-10 px (list
//     not reconstructed: craters aren't drawn anywhere yet).
//   - stays while the body has the _bluesmoke.sha / _bluesmoke / _grensmoke
//     frames of its direction (+0x30); +0x94 = the blast count.
// ===========================================================================
bool CMobileUnit::Die()
{
    if (m_type == 0x2E) {                              // the NAB's blast, kind 0x23
        CProjectile* p = new CProjectile;              // value 0, (x, y) -> (x + 20, y + 20)
        p->Init(0x23, 0, m_x, m_y, m_x + 20, m_y + 20, m_player);
        AddProjectile(p, 0, -1, -1);                   // the object goes
        return false;
    }
    m_wreckTimer = 0x1AE;  m_wreckBlasts = -1;  m_wreckBlown = false;
    m_selected[0] = m_selected[1] = m_selected[2] = false;   // NOT original: the hull stays in the list
    m_attack.kind = 0;  m_target.kind = 0;  m_firing = false;
    m_cmds.clear();  m_engGuard = NULL;                // NOT original: the command list
    if (m_hasBody) {
        m_order = 0;  m_orderQueue.clear();  m_line.clear();  m_path.clear();
        m_targetX = m_x;  m_targetY = m_y;
    }
    if (m_type >= 0x6D && m_type <= 0x71) {
        if (CBuilding* b = TurretParent(this)) b->m_hp = 0;
        return false;
    }
    const int h = m_airborne ? AIR_HEIGHT : 0;         // esi = +0x88 for +0x4B
    const bool adv = m_type == 0x28;
    auto bigExplo = [&]() {
        CEffect* e = new CEffect;
        const int ey = RandN(30) + h + m_y - 15;
        e->Init(RandN(30) + m_x - 15, ey, 3, g_spr_e_unit2, 0, 0x1D, 1, true);
        e->m_type = 6;
        e->m_blast = BLAST_MEDIUM;
        if (adv) AddAirEffect(e);
        else     AddEffect(e);
    };
    bigExplo();
    bigExplo();
    if (!adv) {
        CEffect* e = new CEffect;
        e->Init(m_x, m_y + 7, 5, g_spr_newvrak, 0, 0x14, 1, false);
        AddEffect(e);
    }
    bigExplo();
    bigExplo();
    g_Sound.PlayExplosion(SFX_EXPL_UNIT, m_x, m_y);    // (0x1B, x, y, 0, 0)

    // where the gun lands, by the weight class
    int cls = -1;
    if (m_type >= 1 && m_type <= 15) cls = (m_type - 1) % 3;
    else if (m_type >= 41 && m_type <= 45) cls = 2;
    static const int kReach[3] = { 30, 40, 60 }, kClass[3] = { 2, 2, 3 }, kBlasts[3] = { 2, 3, 4 };
    int tx = m_x, ty = m_y, gunClass = 2, blasts = 2;  // NOT original: the default case leaves them unset
    if (cls >= 0) {
        const int r = kReach[cls];
        tx = m_x + (2 * RandN(2) - 1) * (RandN(r) + r);
        ty = m_y + (2 * RandN(2) - 1) * (RandN(r) + r);
        gunClass = kClass[cls];  blasts = kBlasts[cls];
    }
    if (m_hasGfx && m_gfxKind >= 0 && m_gfxKind <= 14) {
        CProjectile* p = new CProjectile;
        p->Init(m_player == 0 ? 0x0F : 0x10, 0x28, m_x, m_y + m_gfxOffY, tx, ty, m_player);
        p->m_set = m_gfxKind;                          // +0x2680
        p->m_class = gunClass;                         // +0x265C
        AddProjectile(p, 0, -1, -1);
    }
    if (adv) return false;

    SpawnWreckSmoke(m_x, m_y + (m_hasBody ? m_bodyOffY : 0));
    if (!m_hasBody || (unsigned)m_bodyKind >= CH_KINDS || (unsigned)m_bodyDir >= 40) return false;
    if (!g_chSmokeShadow[m_bodyKind][m_bodyDir] || !g_chBlueSmoke[m_bodyKind][m_bodyDir] ||
        !g_chGreenSmoke[m_bodyKind][m_bodyDir]) return false;
    m_wreckBlasts = blasts;                            // +0x94
    m_wreck = true;
    return true;
}

// the hull: +0x90 -= ticks; below 30 once (+0x98) the last blasts
// (at +-15 px): 4 -> one size 3 and three size 2, 3 -> three, 2 -> two
// size 2. Stays while +0x90 >= 0.
bool CMobileUnit::WreckStep()
{
    m_wreckTimer -= g_ticks;
    if (!m_wreckBlown && m_wreckTimer < 30) {
        m_wreckBlown = true;
        auto blast = [&](int size) {
            CEffect* e = new CEffect;
            const int by = RandN(30) + m_y - 15;
            e->InitBlast(RandN(30) + m_x - 15, by, size);
            AddEffect(e);
        };
        switch (m_wreckBlasts) {
        case 4: blast(3);                              // falls through
        case 3: blast(2);                              // falls through
        case 2: blast(2); blast(2); break;
        }
    }
    return m_wreckTimer >= 0;
}

// the unit's cells in the grids are cleared when it goes away
static void ReleaseCells(const CMobileUnit* u)
{
    if (!u->m_hasBody) return;
    DWORD* pos = u->m_airborne ? g_gridAir0 : g_gridGround1;
    DWORD* res = u->m_airborne ? g_gridAir1 : g_gridGround2;
    int a = Cell(u->m_x >> 5, u->m_y >> 5), b = Cell(u->m_nextCx, u->m_nextCy);
    if (pos[a] == (DWORD)u->m_id) pos[a] = 0;
    if (res[b] == (DWORD)u->m_id) res[b] = 0;
    if (res[a] == (DWORD)u->m_id) res[a] = 0;
}

void CMobileUnit::SmoothFrom(int drawnX, int drawnY)
{
    m_smoothX = (float)(drawnX - m_x);
    m_smoothY = (float)(drawnY - m_y);
    const float limit = 10 * 32;                       // too far to glide
    if (fabsf(m_smoothX) > limit || fabsf(m_smoothY) > limit) m_smoothX = m_smoothY = 0;
}

// the server's position; the current order goes on from there
void CMobileUnit::NetPlace(int x, int y, int nextCx, int nextCy)
{
    if (!m_hasBody || m_dead) return;
    const int drawnX = DrawX(), drawnY = DrawY();
    ReleaseCells(this);
    m_x = x;  m_y = y;
    m_cx = x >> 5;  m_cy = y >> 5;
    if (m_order == 2) { nextCx = m_targetX >> 5;  nextCy = m_targetY >> 5; }
    m_nextCx = nextCx;  m_nextCy = nextCy;
    DWORD& pos = (m_airborne ? g_gridAir0 : g_gridGround1)[Cell(m_cx, m_cy)];
    DWORD& res = (m_airborne ? g_gridAir1 : g_gridGround2)[Cell(nextCx, nextCy)];
    if (!pos) pos = m_id;
    if (!res) res = m_id;
    m_path.clear();
    m_line.clear();
    m_repathTimer = m_waitTimer = 0;
    if (m_order == 2) BuildLine(m_line, x, y, m_targetX, m_targetY);
    else if (m_order) BuildLine(m_line, x, y, nextCx * 32 + 16, nextCy * 32 + 16);
    SmoothFrom(drawnX, drawnY);
}

// the server's order: 0 none, 1 move, 2 drive straight
void CMobileUnit::NetOrder(int order, int x, int y, bool reverse)
{
    if (!m_hasBody || m_dead) return;
    if (order == 0) ClearOrder();
    else if (order == 2) OrderDriveOut(x, y);
    else OrderMove(x, y);
    m_reverse = order && reverse;
}

// ===========================================================================
// selection tests
// ===========================================================================
bool CMobileUnit::HitTest(int x, int y) const
{
    if (m_dead || (m_type >= 0x6D && m_type <= 0x71)) return false;
    // rectangle +0x1C/+0x20 (-16, -16), +0x24 (32) x +0x28 (30), moved up by the
    // flying height +0x88 (-64 at Init) for aircraft (+0x4B)
    int l = DrawX() - 16, t = DrawY() - 16 + (m_airborne ? AIR_HEIGHT : 0);
    return x > l && x < l + 32 && y > t && y < t + 30;
}

// Simplified: the overlap must cover a third of the rectangle on both axes
// (the original's exact formula isn't followed).
bool CMobileUnit::BoxTest(int x0, int y0, int x1, int y1) const
{
    if (m_dead || m_airborne || (m_type >= 0x6D && m_type <= 0x71)) return false;
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    int l = DrawX() - 16, t = DrawY() - 16;
    int ox = min(x1, l + 32) - max(x0, l), oy = min(y1, t + 30) - max(y0, t);
    return ox >= 32 / 3 && oy >= 30 / 3;
}

// MoveSelected and the mouse handler: PlayerInput.cpp

static WORD HealthColor16(int r, int g, int b)
{
    if (g_pixelFormat == 2)
        return (WORD)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    return (WORD)(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
}

// Recreates: maxHp/scale sets the framed bar width, hp/scale
// sets its fill, and the original writes a five-row RGB555/RGB565 graphic.
void DrawHpBar16(int maxHp, int hp, int scale, int worldX, int worldY,
                        WORD* bits, int pitch)
{
    if (maxHp <= 0 || scale <= 0) return;
    const int width = maxHp / scale;
    if (width <= 0) return;
    const int filled = max(0, min(width, hp / scale));
    const int x0 = worldX - g_scrollX - width / 2 - 1;
    const int y0 = worldY - g_scrollY;

    WORD rowColor[3];
    if (hp > maxHp / 2) {
        rowColor[0] = HealthColor16(210, 253, 158);
        rowColor[1] = HealthColor16(100, 150, 70);
        rowColor[2] = HealthColor16(55, 100, 30);
    } else if (hp > (maxHp + 3) / 4) {
        rowColor[0] = HealthColor16(255, 240, 160);
        rowColor[1] = HealthColor16(180, 176, 30);
        rowColor[2] = HealthColor16(125, 110, 0);
    } else {
        rowColor[0] = HealthColor16(255, 165, 150);
        rowColor[1] = HealthColor16(195, 70, 15);
        rowColor[2] = HealthColor16(130, 15, 0);
    }

    // frame (colour 1), three rows of fill, the rest 0x66
    FillRect16(x0, y0, x0 + width + 2, y0 + 1, 1, bits, pitch);
    FillRect16(x0, y0 + 4, x0 + width + 2, y0 + 5, 1, bits, pitch);
    FillRect16(x0, y0 + 1, x0 + 1, y0 + 4, 1, bits, pitch);
    FillRect16(x0 + width + 1, y0 + 1, x0 + width + 2, y0 + 4, 1, bits, pitch);
    for (int row = 0; row < 3; ++row) {
        const int sy = y0 + row + 1;
        FillRect16(x0 + 1, sy, x0 + 1 + filled, sy + 1, rowColor[row], bits, pitch);
        FillRect16(x0 + 1 + filled, sy, x0 + 1 + width, sy + 1, 0x66, bits, pitch);
    }
}

// NOT original: damage share bar under a neutral building's HP bar (leader left, other team darkened)
static void DrawDamageBar16(const CBuilding* b, int worldX, int worldY, WORD* bits, int pitch)
{
    if (b->m_maxHp <= 0 || b->m_78 <= 0) return;
    const int width = b->m_maxHp / b->m_78;
    if (width <= 0) return;
    const int x0 = worldX - g_scrollX - width / 2;
    const int y0 = worldY - g_scrollY + 5;               // glued under the HP bar
    const int h = 2;
    const int w = width;

    auto share = [&](int dmg) { return max(0, min(w, dmg * w / b->m_maxHp)); };
    const int blue = share(b->m_damageBy[0]), green = share(b->m_damageBy[1]);
    const WORD cBlue = HealthColor16(60, 140, 255), cGreen = HealthColor16(60, 230, 60);
    const WORD dBlue = HealthColor16(30, 70, 128), dGreen = HealthColor16(30, 115, 30);

    FillRect16(x0 - 1, y0, x0 + w + 1, y0 + h, HealthColor16(9, 9, 9), bits, pitch);
    const bool greenLeads = green >= blue;
    const int lead = greenLeads ? green : blue, back = greenLeads ? blue : green;
    const int backEnd = min(w, lead + back);
    FillRect16(x0, y0, x0 + lead, y0 + h, greenLeads ? cGreen : cBlue, bits, pitch);
    FillRect16(x0 + lead, y0, x0 + backEnd, y0 + h, greenLeads ? dBlue : dGreen, bits, pitch);
}

// NOT original: a debug pixel-line plot clipped to the screen, used below for
// the move-path line and the attack-target "X" (the original has no such
// overlay; DirectDraw itself has no line primitive either).
static void PlotPixel16(int x, int y, WORD color, WORD* bits, int pitch)
{
    PutPixel16(x, y, color, bits, pitch);
}

static void DrawLine16(int x0, int y0, int x1, int y1, WORD color, WORD* bits, int pitch)
{
    int dx = x1 - x0, dy = y1 - y0;
    int steps = max(abs(dx), abs(dy));
    if (steps == 0) { PlotPixel16(x0, y0, color, bits, pitch); return; }
    for (int i = 0; i <= steps; ++i) {
        PlotPixel16(x0 + dx * i / steps, y0 + dy * i / steps, color, bits, pitch);
    }
}

// NOT original: midpoint circle; dotted skips every other step
static void DrawCircle16(int cx, int cy, int r, WORD color, WORD* bits, int pitch, bool dotted)
{
    int x = r, y = 0, err = 1 - r, n = 0;
    while (x >= y) {
        if (!dotted || (n & 1) == 0) {
            PlotPixel16(cx + x, cy + y, color, bits, pitch);  PlotPixel16(cx - x, cy + y, color, bits, pitch);
            PlotPixel16(cx + x, cy - y, color, bits, pitch);  PlotPixel16(cx - x, cy - y, color, bits, pitch);
            PlotPixel16(cx + y, cy + x, color, bits, pitch);  PlotPixel16(cx - y, cy + x, color, bits, pitch);
            PlotPixel16(cx + y, cy - x, color, bits, pitch);  PlotPixel16(cx - y, cy - x, color, bits, pitch);
        }
        ++n;  ++y;
        if (err < 0) err += 2 * y + 1;
        else { --x;  err += 2 * (y - x) + 1; }
    }
}

// a two pixel wide ring
static void DrawRing16(int cx, int cy, int r, WORD color, WORD* bits, int pitch, bool dotted)
{
    DrawCircle16(cx, cy, r, color, bits, pitch, dotted);
    DrawCircle16(cx, cy, r - 1, color, bits, pitch, dotted);
}

// a two pixel wide "X"
static void DrawCross16(int sx, int sy, int r, WORD color, WORD* bits, int pitch)
{
    DrawLine16(sx - r, sy - r, sx + r, sy + r, color, bits, pitch);
    DrawLine16(sx - r + 1, sy - r, sx + r + 1, sy + r, color, bits, pitch);
    DrawLine16(sx - r, sy + r, sx + r, sy - r, color, bits, pitch);
    DrawLine16(sx - r + 1, sy + r, sx + r + 1, sy - r, color, bits, pitch);
}

static bool BuildingSlot(const CBuilding* b, int& player, int& slot);

// NOT original: overlay for a selected unit - a marker on the destination of
// each command in its list (no path lines): X attack, O blue repair / green
// upgrade / orange capture, a small ring on a move's destination cell; a
// dotted blue O on a building the advancer guards. Drawn under the same lock
// as the HP bars so it only shows while the bar itself would.
static void DrawUnitDebugOverlay(const CMobileUnit* u, WORD* bits, int pitch)
{
    const WORD yellow = HealthColor16(255, 255, 0);
    const WORD red = HealthColor16(255, 20, 20);

    if (!u->m_cmds.empty()) {
        for (size_t i = 0; i < u->m_cmds.size(); ++i) {
            const CMobileUnit::Command& c = u->m_cmds[i];
            int wx, wy;
            if (!u->CommandPos(c, wx, wy)) continue;
            const int sx = wx - g_scrollX, sy = wy - g_scrollY;
            switch (c.type) {
            case CMobileUnit::CMD_MOVE:
                DrawCircle16(sx, sy, 3, yellow, bits, pitch, false);
                break;
            case CMobileUnit::CMD_ATTACK:
                DrawCross16(sx, sy, 6, c.force ? HealthColor16(255, 120, 255) : red, bits, pitch);
                break;
            case CMobileUnit::CMD_REPAIR:
                DrawRing16(sx, sy, 10, HealthColor16(60, 140, 255), bits, pitch, false);
                break;
            case CMobileUnit::CMD_UPGRADE:
                DrawRing16(sx, sy, 10, HealthColor16(60, 230, 60), bits, pitch, false);
                break;
            case CMobileUnit::CMD_CAPTURE:
                DrawRing16(sx, sy, 10, HealthColor16(255, 150, 0), bits, pitch, false);
                break;
            }
        }
        return;
    }
    if (u->m_order == 1) {                             // a move outside the list (rally point)
        int fx = u->m_targetX, fy = u->m_targetY;
        if (!u->m_orderQueue.empty()) { fx = u->m_orderQueue.back().x;  fy = u->m_orderQueue.back().y; }
        if (!u->m_attack.kind) DrawCircle16(fx - g_scrollX, fy - g_scrollY, 3, yellow, bits, pitch, false);
    }
    if (u->m_engGuard) {
        const CBuilding* g = u->m_engGuard;
        int gp, gs;
        if (BuildingSlot(g, gp, gs) && !g->m_destroyed)
            DrawRing16(g->m_cx * 32 + g->m_w * 16 - g_scrollX, g->m_cy * 32 + g->m_h * 16 - g_scrollY, 10,
                       HealthColor16(60, 140, 255), bits, pitch, true);
    }

    if (!u->m_attack.kind) return;
    int tx = 0, ty = 0;  bool have = false;
    if (const CMobileUnit* t = TargetUnit(u->m_attack)) { tx = t->m_x;  ty = t->m_y;  have = true; }
    else if (const CBuilding* b = TargetBuilding(u->m_attack)) {
        tx = (b->m_cx + (b->m_w >> 1)) * MAP_CELL + MAP_CELL / 2;
        ty = (b->m_cy + (b->m_h >> 1)) * MAP_CELL + MAP_CELL / 2;
        have = true;
    }
    if (!have) return;
    DrawCross16(tx - g_scrollX, ty - g_scrollY, 6, red, bits, pitch);
}

// share. The former uses scale +0x38
// (16 ground / 20 air); buildings use +0x78 (0x48 sentries / 0x90 buildings).
void DrawHealthBars(int player)
{
    if ((unsigned)player >= MAX_PLAYERS) return;
    ScreenLock sc;
    if (!sc.ok) return;
    WORD* const bits = sc.bits;
    const int pitch = sc.pitch;

    for (int owner = 0; owner < MAX_PLAYERS; ++owner)
        for (int i = 0; i < g_unitCount[owner]; ++i) {
            CMobileUnit* u = g_units[owner][i];
            if (!u || u->m_dead || !u->m_selected[player]) continue;
            // y + bar offset +0x64 (-25 ground, -23 aircraft,
            // ) + for aircraft the bob table [+0x84] + height +0x88
            const int barY = u->DrawY() + (u->m_airborne ? -23 + AIR_HEIGHT + AirBob(u->m_bob) : -25);
            DrawHpBar16(u->m_maxHp, u->m_hp, u->m_hpBarScale, u->DrawX(), barY, bits, pitch);
            DrawUnitDebugOverlay(u, bits, pitch);           // NOT original: debug path/target overlay
        }
    // every player's buildings; the bar shows
    // for the ones the local player selected and the one under the cursor
    // (pick grid at the controller cell +0x48 / +0x4C)
    const CBuilding* hovered = HoveredBuilding();
    for (int owner = 0; owner < MAX_PLAYERS; ++owner)
    for (int i = 0; i < g_buildingCount[owner]; ++i) {
        CBuilding* b = g_buildings[owner][i];
        if (!b) continue;
        // selected by the local player with a rally point set (+0x2C0
        // +0x2C4 != -1): extras\rallypoint[+0x60] added there with the depth test
        // (flag 1); +0x60 runs 0..15, one frame every 3 ticks (Update)
        if (b->m_selected[player] && b->m_rallyX != -1 && b->m_rallyY != -1)
            DrawSpriteAdd(b->m_rallyX, b->m_rallyY, true, g_spr_rallypoint[b->m_blink & 15], bits, pitch);
        // the bar and the shield need +0x69 clear and the building
        // selected or hovered
        if (b->m_destroyed || !b->m_selected[player] && b != hovered) continue;
        const int x = (b->m_cx * 2 + b->m_w) * (MAP_CELL / 2);
        // +0x120 is cy * 32 (CBuilding::Update); passes it
        // straight to (selected) / (hovered)
        const int y = b->m_cy * MAP_CELL;
        if (!b->m_building) {                          // NOT original: no bar while under construction
            DrawHpBar16(b->m_maxHp, b->m_hp, b->m_78, x, y, bits, pitch);
            if (b->m_player == 2) DrawDamageBar16(b, x, y, bits, pitch);
        }
        // satellite protection (+0x114, .edt r14: advancers over the
        // building get shot by the satellite laser) - satelite_protection[0]
        // at (centre x, +0x120 - 9), just above the bar (no depth)
        // NOT original: drawn as outlined text centred above the bar (screen coords)
        if (b->m_114 != 0) {
            static const char kSatText[] = "Satellite protection";
            const int w = SpriteTextWidth(kSatText, 1, FONT_MEDIUM_I) + 2;
            DrawOutlinedText(x - g_scrollX - w / 2, y - g_scrollY - 16, kSatText, bits, pitch,
                             FONT_MEDIUM_I, 0xFF, 0xFF, 0xFF);
        }
    }
}

// ===========================================================================
// graphics draw(x, y, highlight, dst, pitch)
//  frame = +0x50 * segment + +0x6C; blue when the owner (+0x04 -> +0x44) is 0.
//  While firing (+0x214) the segment comes from the current sequence entry.
//  The original draws with the depth test (the building masks hide
//  the gun behind them) and adds the frame again when highlighted.
// ===========================================================================
void CMobileUnit::Turn::See(int now)
{
    if (now == dir) return;
    from = dir;  dir = now;  start = g_clockTotal;
}

int CMobileUnit::Turn::Ticks() const { return g_clockTotal - start; }

void CMobileUnit::Draw(WORD* bits, int pitch)
{
    if (m_dead || !m_hasGfx) return;
    int seg = m_firing ? m_seq[m_seqIdx].seg : m_gfxSeg;
    int f = m_gfxFramesPerSeg * seg + m_gfxDir;
    if (f < 0 || f >= 150) return;
    const SowFrame* frames = (m_player == 0 ? g_unitBlue : g_unitGreen)[m_gfxKind];
    SowFrame frame = frames[f];
    m_gfxTurn.See(m_gfxDir);
    if (!m_firing && m_gfxTurn.from >= 0)
        frame = FrameAfter(frames[f - m_gfxDir + m_gfxTurn.from], frame, m_gfxTurn.Ticks(), m_rotDelay);
    // NOT original: turret shadow; recoil frames without their own use the first segment's
    SowFrame shadow = g_unitShadow[m_gfxKind][f];
    if (!shadow) shadow = g_unitShadow[m_gfxKind][m_gfxDir];
    DrawSpriteShadowDepth(DrawX() + m_gfxOffX, DrawY() + m_gfxOffY, shadow, bits, pitch);
    DrawSpriteUnit(DrawX() + m_gfxOffX, DrawY() + m_gfxOffY, frame, bits, pitch);
    if (m_blinkOn && m_blinkPhase)                     // highlight: the frame added again
        DrawSpriteAdd(DrawX() + m_gfxOffX, DrawY() + m_gfxOffY, true, frame, bits, pitch);
}

// ===========================================================================
// body draw (chassis): frame = track frame (+0x44) *
//  directions (+0x08) + direction (+0x30), into +0x40. Shadow
// (ch?_blue.sha, only where no building mask is in front), then
//  the sprite (with the depth test), blue when the owner (+0x10) is
//  0. The destroyed variant (+0x04 -> +0x2C: _bluesmoke / _grensmoke) isn't
//  used yet. Aircraft (+0x4B) are not in this pass: see DrawAirBody.
// ===========================================================================
static int BodyFrame(const CMobileUnit* u)
{
    // body +0x40: sets it to the track frame (anim * dirs + dir) for every
    // type but 0x28, whose frame is the hover loop
    return (u->m_type == 0x28) ? u->m_hoverFrame : u->m_bodyAnim * u->m_bodyDirs + u->m_bodyDir;
}

void CMobileUnit::DrawBody(WORD* bits, int pitch)
{
    if (m_dead && m_wreck && m_hasBody && (unsigned)m_bodyKind < CH_KINDS && (unsigned)m_bodyDir < 40) {
        // with +0x2C: the burnt hull of the direction +0x30
        // _bluesmoke.sha and _bluesmoke / _grensmoke
        const int x = DrawX(), y = DrawY() + m_bodyOffY;
        if (g_chSmokeShadow[m_bodyKind][m_bodyDir])
            DrawSpriteShadowDepth(x, y, g_chSmokeShadow[m_bodyKind][m_bodyDir], bits, pitch);
        DrawSpriteUnit(x, y, (m_player == 0 ? g_chBlueSmoke : g_chGreenSmoke)[m_bodyKind][m_bodyDir], bits, pitch);
        return;
    }
    if (m_dead || !m_hasBody || (unsigned)m_bodyKind >= CH_KINDS) return;
    int f = BodyFrame(this);
    if (f < 0 || f >= 200) return;
    int x = DrawX(), y = DrawY() + m_bodyOffY;         // +0x28 = 0 / +0x2C
    if (g_chBlueShadow[m_bodyKind][f])
        DrawSpriteShadowDepth(x, y, g_chBlueShadow[m_bodyKind][f], bits, pitch);
    const SowFrame* frames = (m_player == 0 ? g_chBlue : g_chGreen)[m_bodyKind];
    SowFrame frame = frames[f];
    m_bodyTurn.See(m_bodyDir);
    if (m_type != 0x28 && m_bodyTurn.from >= 0)
        frame = FrameAfter(frames[f - m_bodyDir + m_bodyTurn.from], frame, m_bodyTurn.Ticks(), m_bodyRotDelay + 1);
    DrawSpriteUnit(x, y, frame, bits, pitch);
    if (m_blinkOn && m_blinkPhase)                     // NOT verified: the chassis highlighted as the gun
        DrawSpriteAdd(x, y, true, frame, bits, pitch);
}

// the aircraft's shadow on the ground at (x, y), the
// plain .sha darkening (no depth test)
void CMobileUnit::DrawAirShadow(WORD* bits, int pitch)
{
    if (m_dead || !m_hasBody || (unsigned)m_bodyKind >= CH_KINDS) return;
    int f = BodyFrame(this);
    if (f < 0 || f >= 200 || !g_chBlueShadow[m_bodyKind][f]) return;
    DrawSpriteShadow(DrawX(), DrawY() + m_bodyOffY, g_chBlueShadow[m_bodyKind][f], bits, pitch, false);
}

// the aircraft's body at y + bob [+0x84]
// height +0x88, plain DrawSprite (no depth test: it flies over the
// buildings), the frame added again when highlighted. The gun part
// and the muzzle flash of an aircraft are not drawn (only the ground pass calls
void CMobileUnit::DrawAirBody(WORD* bits, int pitch)
{
    if (m_dead || !m_hasBody || (unsigned)m_bodyKind >= CH_KINDS) return;
    int f = BodyFrame(this);
    if (f < 0 || f >= 200) return;
    int x = DrawX(), y = DrawY() + AirBob(m_bob) + AIR_HEIGHT + m_bodyOffY;
    SowFrame frame = (m_player == 0 ? g_chBlue : g_chGreen)[m_bodyKind][f];
    DrawSprite(x, y, false, frame, bits, pitch);
    if (m_blinkOn && m_blinkPhase)
        DrawSpriteAdd(x, y, false, frame, bits, pitch);
}

// built
int AirBob(int i)
{
    static const signed char k[42] = {
        -6, -6, -6, -6, -5, -5, -5, -4, -4, -3, -2, -1, 0, 1, 2, 3, 4, 4, 5, 5, 5,
         6,  6,  6,  6,  5,  5,  5,  4,  4,  3,  2,  1, 0, -1, -2, -3, -4, -4, -5, -5, -5 };
    return (unsigned)i < 42 ? k[i] : 0;
}

// ===========================================================================
// muzzle flash: g_unitFire[fire][flash * 32 + dir], additive
// ===========================================================================
void CMobileUnit::DrawFlash(WORD* bits, int pitch)
{
    if (m_dead || !m_hasGfx || !m_firing || m_gfxFire < 0) return;
    int flash = m_seq[m_seqIdx].flash;
    if (flash < 0) return;
    int f = flash * m_gfxFramesPerSeg + m_gfxDir;
    if (f < 0 || f >= 164) return;
    SowFrame frame = g_unitFire[m_gfxFire][f];
    if (InbetweensFor(frame, m_player)) {
        const int next = m_seqIdx + 1 < m_seqCount ? m_seq[m_seqIdx + 1].flash : -1;
        SowFrame to = next < 0 ? NULL : g_unitFire[m_gfxFire][next * m_gfxFramesPerSeg + m_gfxDir];
        frame = FrameBefore(frame, to, m_stepDelay - m_stepTimer, m_stepDelay + 1);
    }
    Gfx::GlowScope glow;
    DrawSpriteAdd(DrawX() + m_gfxOffX, DrawY() + m_gfxOffY, false, frame, bits, pitch);
}

// ---------------------------------------------------------------------------
//  Block map access for the input code (sentry placement, MoveSelected)
// ---------------------------------------------------------------------------
bool UnitCellBlocked(int cx, int cy) { return Blocked(cx, cy); }
void RebuildBlockMap() { BuildBlockMap(); }

// ===========================================================================
// body attack step. The target (+0x7C) is looked up
//  kind, unit / building; gone -> +0x7C = 0). With +0x158
//  set (a building was chased already) nothing more happens; the advancer
//  doesn't chase buildings. The target cell is the unit's cell or the
//  footprint centre (+0x04 + +0x14 / 2). When the cell distance is
//  more than the range +0x154 - 1, picks the cell to go to
//  none -> the target (+0x5C/+0x60) becomes the position; a cell other than the
//  unit's own -> SetOrder(1, its centre). A building target then sets +0x158.
//  (the order), by the idle body every tick
//  and before each repath of a moving one.
// ===========================================================================

// the cell `range` steps from the target on the shortest way to
// the unit. A wave from the unit's cell over the position grid
// (cells with no unit and no wall; inside 7 x 7 around the target the cells
// holding the target itself are opened, the target cell is closed) with three
// queues: orthogonal neighbours (x-1,y) (x+1,y) (x,y-1) (x,y+1) into the next
// wave, diagonals into the one after; until a cell next to the target comes
// out of the queue (at most 0x1F40 queued, 0x1F40 stamps; both queues empty ->
// fail, 'Unit find way unreachable!!!'). Then from the target cell down the
// smallest stamps, `range` steps or until the unit's cell. Aircraft targets
// (kind 4) go to (not decoded).
static bool ChaseCell(int ux, int uy, int tx, int ty, int range, CBuilding* tb, bool flying, int& rx, int& ry)
{
    rx = ry = -1;
    const int reach2 = (range - 1) * (range - 1);
    bool direct = false;
    WaveReset();
    const DWORD G = s_waveG;
    auto inMap = [](int x, int y) { return (unsigned)x < (unsigned)g_mapW && (unsigned)y < (unsigned)g_mapH; };
    auto opened = [&](int x, int y) {                  // the target's own cells
        return tb && abs(x - tx) <= 3 && abs(y - ty) <= 3 && tb->Covers(x, y);
    };
    auto isFree = [&](int x, int y) -> bool {
        if (!inMap(x, y) || (x == tx && y == ty)) return false;          // 0xFFFFFE
        if (s_waveGrid[Cell(x, y)] >= G) return false;
        if (opened(x, y)) return true;
        return s_block[Cell(x, y)] == 0 && g_gridGround1[Cell(x, y)] == 0;
    };
    static POINT q[3][0x1F40 + 16];
    int qn[3] = { 1, 0, 0 };
    int cur = 0, orth = 1, diag = 2;
    q[0][0].x = ux;  q[0][0].y = uy;
    s_waveGrid[Cell(ux, uy)] = G;
    DWORD S = G + 1;
    bool found = false;
    for (;;) {
        for (int i = 0; i < qn[cur] && !found; ++i) {
            const int x = q[cur][i].x, y = q[cur][i].y;
            if (abs(x - tx) < 2 && abs(y - ty) < 2) { found = true; break; }
            // NOT original (the air version isn't decoded): a flying
            // target may hover over a building, where no free cell lies next to
            // it - the first reachable cell within range will do
            if (flying && (x - tx) * (x - tx) + (y - ty) * (y - ty) <= reach2) {
                rx = x;  ry = y;  direct = true;  found = true;  break;
            }
            auto visit = [&](int nx, int ny, int qi, DWORD st) {
                if (qn[qi] >= 0x1F40 + 8 || !isFree(nx, ny)) return;
                s_waveGrid[Cell(nx, ny)] = st;
                q[qi][qn[qi]].x = nx;  q[qi][qn[qi]].y = ny;  ++qn[qi];
            };
            visit(x - 1, y, orth, S);
            visit(x + 1, y, orth, S);
            visit(x, y - 1, orth, S);
            visit(x, y + 1, orth, S);
            visit(x - 1, y - 1, diag, S + 1);
            visit(x + 1, y - 1, diag, S + 1);
            visit(x - 1, y + 1, diag, S + 1);
            visit(x + 1, y + 1, diag, S + 1);
        }
        if (found) break;
        ++S;
        if (qn[orth] > 0x1F40 || S > G + 0x1F40) break;
        if (qn[orth] == 0 && qn[diag] == 0) break;     // unreachable
        qn[cur] = 0;
        const int c = cur;  cur = orth;  orth = diag;  diag = c;
    }
    if (found && !direct) {
        // from the target down the stamps
        static const int ox[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
        static const int oy[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
        int x = tx, y = ty;
        DWORD here = 0xFFFFFFFE;
        bool ok = true;
        for (int left = range; left > 0; ) {
            --left;
            if (x == ux && y == uy) break;
            int bx = 0, by = 0;
            for (int k = 0; k < 8; ++k) {
                const int nx = x + ox[k], ny = y + oy[k];
                if ((unsigned)nx >= MAP_MAX || (unsigned)ny >= MAP_MAX) continue;
                const DWORD v = s_waveGrid[Cell(nx, ny)];
                if (v < here && v >= G) { here = v; bx = nx; by = ny; }
            }
            if (bx == 0 && by == 0) { ok = false; break; }
            x = bx;  y = by;
            // NOT original: a short range can end inside the building, where
            // the ground path can't go - walk on until the footprint is left
            if (left == 0 && tb && tb->Covers(x, y) && !(x == ux && y == uy)) ++left;
        }
        if (ok) { rx = x;  ry = y; }
    }
    s_waveG = S + 2;
    return rx >= 0;
}

void CMobileUnit::ChaseAttackTarget()
{
    if (!m_attack.kind) return;
    int tx, ty;
    CBuilding* tb = NULL;
    bool flying = false;
    if (m_attack.kind == 1) {
        const CMobileUnit* t = TargetUnit(m_attack);
        if (!t) { m_attack.kind = 0; return; }
        if (m_chaseDone) return;
        flying = t->m_airborne;
        tx = t->m_x >> 5;  ty = t->m_y >> 5;
    } else if (m_attack.kind == 2) {
        if (m_type == 0x28) return;
        tb = TargetBuilding(m_attack);
        if (!tb) { m_attack.kind = 0; return; }
        if (m_chaseDone) return;
        tx = tb->m_cx + (tb->m_w >> 1);  ty = tb->m_cy + (tb->m_h >> 1);
    } else { m_attack.kind = 0; return; }
    const int ux = m_x >> 5, uy = m_y >> 5;
    const int dx = ux - tx, dy = uy - ty;
    const int dist = (int)sqrt((double)(dx * dx + dy * dy));
    if (dist > m_chaseRange - 1) {                     // body +0x154, not the gun range
        int rx, ry;
        if (!ChaseCell(ux, uy, tx, ty, m_chaseRange, tb, flying, rx, ry)) {
            m_targetX = m_x;  m_targetY = m_y;
            m_chaseWait = 30 + RandN(30);  // NOT original: retry later (CPU)
        } else if (m_x != rx * 32 + 16 || m_y != ry * 32 + 16) {
            OrderMove(rx * 32 + 16, ry * 32 + 16);
        }
    }
    if (m_attack.kind == 2) m_chaseDone = true;
}

// ===========================================================================
// AttackOrder(targetId, force): +0x7C = target; the body (+0x08)
//  gets +0x158 = 0 and (move into range). Without force (Ctrl/Alt)
//  +0x7C is cleared again, except for type 0x2E - the gun then picks its own
//  targets. Type 0x2E ignores the order on lands 3 and 8. Network games queue
//  the order instead.
// ===========================================================================
void CMobileUnit::OrderAttack(const Target& t, bool force, bool sticky)
{
    extern int g_lastLevel;
    if (m_dead) return;                                // a burning hull takes no orders
    if ((g_lastLevel == 3 || g_lastLevel == 8) && m_type == 0x2E) return;
    m_attack = t;
    m_attackForce = force || m_type == 0x2E;
    m_attackSticky = sticky;
    m_chaseDone = false;  m_chaseWait = 0;             // body +0x158
    if (m_hasBody) ChaseAttackTarget();
}

// ===========================================================================
// CreateObject(cx, cy, player, type, id) – the id == 0 path
//  first empty slot below the count, else a new one (at most 1000).
//  Counts per player + player * 0x80 + 0x0C: factory releases only.
// ===========================================================================
static CMobileUnit* NewUnit(int player, int slot, int cx, int cy, int type);
CMobileUnit* CreateUnitObject(int cx, int cy, int player, int type)
{
    if (g_remoteSim) return NULL;
    if (cx < 0 || cy < 0 || (unsigned)player >= 3) return NULL;
    int slot = 0;
    while (slot < g_unitCount[player] && g_units[player][slot]) ++slot;
    if (slot >= MAX_UNITS) return NULL;
    return NewUnit(player, slot, cx, cy, type);
}

static CMobileUnit* NewUnit(int player, int slot, int cx, int cy, int type)
{
    static unsigned s_serial;
    CMobileUnit* u = new CMobileUnit;                              // operator new(0xA0)
    if (!u->Init(cx, cy, player, type)) { delete u; return NULL; }
    u->m_serial = ++s_serial;
    g_units[player][slot] = u;
    if (slot >= g_unitCount[player]) g_unitCount[player] = slot + 1;
    u->m_id = player * MAX_UNITS + slot + 1;           // NOT original id scheme
    if (u->m_hasBody && cx < MAP_MAX && cy < MAP_MAX) {
        // position / reservation; aircraft
        (u->m_airborne ? g_gridAir0 : g_gridGround1)[cx * MAP_MAX + cy] = u->m_id;
        (u->m_airborne ? g_gridAir1 : g_gridGround2)[cx * MAP_MAX + cy] = u->m_id;
    }
    return u;
}

void FreeUnits()
{
    UnitGroups_Clear();                                // NOT original
    for (int p = 0; p < 3; ++p) {
        for (int i = 0; i < MAX_UNITS; ++i) {
            delete g_units[p][i];
            g_units[p][i] = NULL;
        }
        g_unitCount[p] = 0;
    }
}

// ===========================================================================
// unit step: for every object; false clears the slot
// ===========================================================================
// (once a game second): the position and reservation grids become copies of the ground
// air layer, then every unit with a body writes its id (0xFFFFFD when dead)
// at its cell (position) and at its next cell (reservation)
void RebuildUnitGrids()
{
    memcpy(g_gridGround1, g_Map.m_ground, sizeof g_gridGround1);
    memcpy(g_gridGround2, g_Map.m_ground, sizeof g_gridGround2);
    memcpy(g_gridAir0,    g_Map.m_air,    sizeof g_gridAir0);
    memcpy(g_gridAir1,    g_Map.m_air,    sizeof g_gridAir1);
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < g_unitCount[p] && i < MAX_UNITS; ++i) {
            const CMobileUnit* u = g_units[p][i];
            if (!u || !u->m_hasBody) continue;
            DWORD* pos = u->m_airborne ? g_gridAir0 : g_gridGround1;
            DWORD* res = u->m_airborne ? g_gridAir1 : g_gridGround2;
            const DWORD v = u->m_dead ? 0xFFFFFD : (DWORD)u->m_id;
            const int cx = u->m_x >> 5, cy = u->m_y >> 5;
            if ((unsigned)cx < MAP_MAX && (unsigned)cy < MAP_MAX) pos[Cell(cx, cy)] = v;
            if ((unsigned)u->m_nextCx < MAP_MAX && (unsigned)u->m_nextCy < MAP_MAX) res[Cell(u->m_nextCx, u->m_nextCy)] = v;
        }
}

void PrepareUnitStep()
{
    BuildBlockMap();                                   // NOT original, for the path search
}

// NOT original: slots are reused, so nothing may keep pointing at a removed unit's slot
static void ForgetUnitSlot(int player, int slot)
{
    auto forget = [player, slot](CMobileUnit::Target& t) {
        if (t.kind == 1 && t.player == player && t.slot == slot) t.kind = 0;
    };
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < g_unitCount[p] && i < MAX_UNITS; ++i)
            if (CMobileUnit* u = g_units[p][i]) {
                forget(u->m_target);
                forget(u->m_attack);
                for (CMobileUnit::Command& c : u->m_cmds)
                    if (c.type == CMobileUnit::CMD_ATTACK) forget(c.target);
            }
    Projectiles_ForgetUnit(player, slot);
    const int id = player * MAX_UNITS + slot + 1;
    for (int i = 0; i < g_buildingCount[player]; ++i)
        if (CBuilding* b = GetBuilding(player, i))
            if (b->m_advancer == id) b->m_advancer = 0;
}

static void RemoveUnit(int p, int slot)
{
    CMobileUnit* u = g_units[p][slot];
    NoteAdvancerGone(u);
    UnitGroups_Forget(u);                              // NOT original
    delete u;
    g_units[p][slot] = NULL;
    ForgetUnitSlot(p, slot);
}

CMobileUnit* SpawnUnitAt(int player, int slot, int type, int x, int y)
{
    if (g_units[player][slot]) { ReleaseCells(g_units[player][slot]); RemoveUnit(player, slot); }
    CMobileUnit* u = NewUnit(player, slot, x >> 5, y >> 5, type);
    if (u) { u->m_x = u->m_targetX = x;  u->m_y = u->m_targetY = y; }
    return u;
}

void UpdateUnits(int p)
{
    if ((unsigned)p >= 3) return;
    for (int i = 0; i < g_unitCount[p] && i < MAX_UNITS; ++i) {
        CMobileUnit* u = g_units[p][i];
        if (u && !u->Update()) {
            ++g_playerStats[p][STAT_UNITS_LOST];       // [ + p*0x80]
            RemoveUnit(p, i);
        }
    }
}

// ===========================================================================
// UnitOfId. NOT original: ids here are player * 1000 + slot + 1
//  (see CreateUnitObject), so the slot is computed instead of searched.
// ===========================================================================
CMobileUnit* UnitById(int id)
{
    if (id <= 0) return NULL;
    const int p = (id - 1) / MAX_UNITS, slot = (id - 1) % MAX_UNITS;
    if (p >= 3) return NULL;
    CMobileUnit* u = g_units[p][slot];
    return (u && u->m_id == id) ? u : NULL;
}

// ===========================================================================
// unit passes: (graphics) for every object of every
//  player, then (muzzle flash); projectiles / blasts last
//  (the passes body and bars aren't reconstructed)
// ===========================================================================
// the list gets every object without
// (+0x4B == 0), later with the air flag, each shell-sorted by y (+0x18)
static std::vector<CMobileUnit*> s_drawList;
static void BuildDrawList(bool air)
{
    s_drawList.clear();
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < g_unitCount[p] && i < MAX_UNITS; ++i)
            if (CMobileUnit* u = g_units[p][i])
                if (u->m_airborne == air) s_drawList.push_back(u);
    std::stable_sort(s_drawList.begin(), s_drawList.end(),
        [](const CMobileUnit* a, const CMobileUnit* b) { return (unsigned)a->DrawY() < (unsigned)b->DrawY(); });
}

void DrawUnits()
{
    ScreenLock sc;
    if (!sc.ok) return;
    BuildDrawList(false);
    // trees stand between the units: one group of units per gap between visible trees
    for (size_t i = 0, end; i < s_drawList.size(); i = end) {
        DrawTreesBehind(s_drawList[i]->DrawY());
        const int tree = NextTreeY();
        for (end = i + 1; end < s_drawList.size() && s_drawList[end]->DrawY() <= tree; ++end) {}
        for (size_t k = i; k < end; ++k) s_drawList[k]->DrawBody(sc.bits, sc.pitch);    // bodies
        for (size_t k = i; k < end; ++k) s_drawList[k]->Draw(sc.bits, sc.pitch);        // guns
        for (size_t k = i; k < end; ++k) s_drawList[k]->DrawFlash(sc.bits, sc.pitch);   // muzzle flash
    }
    DrawTreesBehind(INT_MAX);
}

// shadows after the aircraft / cloud shadows, and
// bodies after the projectile sprites
// so the advancer's engineer shots (kinds 0x13..0x15) lie under it
void DrawAirUnits(bool bodies)
{
    ScreenLock sc;
    if (!sc.ok) return;
    BuildDrawList(true);
    for (CMobileUnit* u : s_drawList)
        if (bodies) u->DrawAirBody(sc.bits, sc.pitch);
        else        u->DrawAirShadow(sc.bits, sc.pitch);
}

// ===========================================================================
//  The advancer (type 0x28) engineer actions
//
// repair / upgrade / capture (building id)
//  only for a type 0x28 with a body and an existing building. Network games
//  queue the order (CArrays, sound 0x37)
//  otherwise the target point is the entrance cell centre
// * 32 + 16), +0x7C = id, the body action
// (+0xF4/+0xF8 point, +0x100 id, +0xFC = 2 / 3 / 1
//  projectile kind +0x130 = 0x13 / 0x14 / 0x15, sound 0x37 for the local
//  player) and SetOrder(1, point); the local player's building blinks.
//  NOT original: +0x7C (the attack target field) isn't set - the gun of the
//  1I would otherwise fire on the building.
// ===========================================================================
void CMobileUnit::EngineerOrder(CBuilding* b, int action, bool feedback)
{
    if (m_type != 0x28 || !m_hasBody || m_dead || !b) return;
    const int px = BuildingEntranceX(b) * 32 + 16, py = BuildingEntranceY(b) * 32 + 16;
    m_engX = px;  m_engY = py;                         // +0xF4 / +0xF8
    m_engTarget = b;                                   // +0x100
    m_engAction = action;                              // +0xFC
    m_engKind = action == ENG_REPAIR ? 0x13 : action == ENG_UPGRADE ? 0x14 : 0x15;   // +0x130
    if (feedback && m_player == g_curProfile) g_Sound.Play(SFX_TT_DEST);   // 0x37
    OrderMove(px, py);
    if (feedback && m_player == g_curProfile) b->StartBlink();
}

// the building (alive or ruin) whose footprint holds the cell: the id the
// original reads from the stamp grid
CBuilding* BuildingOnCell(int cx, int cy)
{
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i) {
            CBuilding* b = g_buildings[p][i];
            if (b && b->Covers(cx, cy)) return b;
        }
    return NULL;
}

static bool BuildingSlot(const CBuilding* b, int& player, int& slot)
{
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i)
            if (g_buildings[p][i] == b) { player = p; slot = i; return true; }
    return false;
}

// ===========================================================================
// EngineerStep(x, y), every tick of a type 0x28 body before its order
//   - (+0x54 / +0x40: a 0..31 frame counter, one step every 3 ticks)
//   - idle (+0xE0 == 0) with an action but not in the target's 32 px cell:
//     the action is dropped (+0xFC = 0)
//   - upgrade: in the cell while the weapon is busy -> +0x14C = 1, away -> 0
//   - single player, idle and weapon state 0: +0x150 counts to 420, then
//     event 10 "advancer disengaged" at (x, y) and +0x150 = -840; else 0
//   weapon timer: state 6 counts +0x120 down to 0, then state 0
//   - at the order's point == the action point, action set, weapon ready
//     (+0x108) and state 0: the building on the cell must be the target
//     (+0x100) and not destroyed (+0x69); repair needs hp < max (+0x74 / +0x70),
//     upgrade a line left (+0x144 < +0x140), else drops the action.
//     Then (timer = 10 + rand(0), state 2) and the weapon's Fire
// one projectile of
//     kind +0x130 and value 1 from the advancer down to the building, state 6.
//     Every third shot (+0x15C, max 3) plays its sound
//     0x13 -> 0x39 tt_repair, 0x14 -> 0x3A tt_upgrade, 0x15 -> 0x35 tt_capture.
// ===========================================================================
void CMobileUnit::EngineerStep()
{
    if (--m_hoverTimer < 0) {                          // one frame every 3 ticks
        m_hoverTimer = 2;
        if (++m_hoverFrame > 31) m_hoverFrame = 0;
    }
    const int x = m_x, y = m_y;
    const bool away = ((m_engX ^ x) & ~31) || ((m_engY ^ y) & ~31);
    if (!m_order && m_engAction && away)
        m_engAction = ENG_NONE;
    if (m_engAction == ENG_UPGRADE) {
        if (away) m_engOnSite = false;
        else if (m_engState != 0) m_engOnSite = true;
    }
    // NOT original: an advancer that repaired a building on a player command
    // watches it and goes back to repair it whenever it is damaged
    if (m_engGuard) {
        int gp, gs;
        if (!BuildingSlot(m_engGuard, gp, gs) || m_engGuard->m_destroyed || m_engGuard->m_hp <= 0 ||
            m_engGuard->m_player != m_player)
            m_engGuard = NULL;
        else if (--m_guardTimer <= 0) {
            m_guardTimer = 20;                         // a failed trip isn't retried every tick
            if (m_cmds.empty() && !m_order && !m_engAction && m_engState == 0 &&
                m_engGuard->m_hp < m_engGuard->m_maxHp)
                EngineerOrder(m_engGuard, ENG_REPAIR, false);
        }
    }
    if (!m_order && m_engState == 0 && !m_engGuard) {  // (single player)
        // NOT original: the delay comes from Options (original 420 ticks, reset -840)
        if (g_advancerIdleSec >= ADVANCER_IDLE_OFF) m_engIdle = 0;
        else if (++m_engIdle >= g_advancerIdleSec * 60) {
            m_engIdle = -2 * g_advancerIdleSec * 60;
            AddGameEvent(10, x, y, m_player);
        }
    } else
        m_engIdle = 0;

    if (m_engTimer > 2 * 10) m_engTimer = 10;
    if (m_engState == 6 && --m_engTimer <= 0) { m_engTimer = 0; m_engState = 0; }

    if (x != m_targetX || y != m_targetY || m_targetX != m_engX || m_targetY != m_engY) return;
    if (!m_engAction || m_engState != 0) return;
    CBuilding* b = BuildingOnCell(x >> 5, y >> 5);
    bool ok = b && b == m_engTarget && !b->m_destroyed;
    if (ok && m_engKind == 0x13 && b->m_hp >= b->m_maxHp) ok = false;
    if (ok && m_engKind == 0x14 && b->m_144 >= b->m_productionCount) ok = false;
    int bp = 0, bs = 0;
    if (ok && !BuildingSlot(b, bp, bs)) ok = false;
    if (!ok) { EngineerClear(); return; }

    m_engTimer = 10;  m_engState = 2;
    CProjectile* pr = new CProjectile;                 // (spread +0x11C = 1: no scatter)
    pr->Init(m_engKind, 1, x, y + AIR_HEIGHT, m_engX, m_engY, m_player);
    AddProjectile(pr, 2, bp, bs);
    m_engState = 6;                                    // +0x144
    if (m_engShots > 3) m_engShots = 3;
    if (--m_engShots <= 0) {
        m_engShots = 3;
        g_Sound.Play(m_engKind == 0x13 ? SFX_TT_REPAIR : m_engKind == 0x14 ? SFX_TT_UPGRADE : SFX_TT_CAPTURE,
                     x, y + AIR_HEIGHT);                // at the projectile
    }
}

// every advancer of every player whose action targets
// the building drops it; with doneEvent (repair: 0x17 sentry
// 0x18 building) the event goes to the advancer's owner at (y, y) as
void ClearEngineersOn(const CBuilding* b, int doneEvent)
{
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < g_unitCount[p] && i < MAX_UNITS; ++i) {
            CMobileUnit* u = g_units[p][i];
            if (!u || u->m_type != 0x28 || !u->m_hasBody || u->m_engTarget != b) continue;
            u->EngineerClear();
            // NOT original: announced once per player command, so a guarded
            // building taking chip damage doesn't repeat "repaired" every tick
            if (doneEvent && u->m_repairAnnounceReady) {
                u->m_repairAnnounceReady = false;
                AddGameEvent(doneEvent, u->m_y, u->m_y, u->m_player);
            }
        }
}

// ===========================================================================
//  NOT original: the player's command list (see Unit.h m_cmds)
// ===========================================================================
enum { MAX_COMMANDS = 32 };

// the building of an engineer command, NULL once it is gone or was replaced
static CBuilding* CommandBuilding(const CMobileUnit::Command& c)
{
    if (!c.bld) return NULL;
    CBuilding* b = GetBuilding(c.target.player, c.target.slot);
    return (b == c.bld && !b->m_destroyed && b->m_hp > 0) ? b : NULL;
}

bool CMobileUnit::CommandPos(const Command& c, int& x, int& y) const
{
    switch (c.type) {
    case CMD_MOVE:
        x = c.x;  y = c.y;
        return true;
    case CMD_ATTACK:
        if (const CBuilding* b = TargetBuilding(c.target)) {
            x = b->m_cx * 32 + b->m_w * 16;  y = b->m_cy * 32 + b->m_h * 16;
            return true;
        }
        if (const CMobileUnit* u = TargetUnit(c.target)) {
            x = u->m_x;  y = u->m_y + (u->m_airborne ? AIR_HEIGHT + AirBob(u->m_bob) : 0);
            return true;
        }
        return false;
    default:
        if (const CBuilding* b = CommandBuilding(c)) {
            x = b->m_cx * 32 + b->m_w * 16;  y = b->m_cy * 32 + b->m_h * 16;
            return true;
        }
        return false;
    }
}

void CMobileUnit::PlannedPos(int& x, int& y) const
{
    for (size_t i = m_cmds.size(); i-- > 0; ) {
        const Command& c = m_cmds[i];
        if (c.type == CMD_MOVE) { x = c.x;  y = c.y;  return; }
        if (c.type != CMD_ATTACK)
            if (const CBuilding* b = CommandBuilding(c)) {   // the advancer stops at the entrance
                x = BuildingEntranceX(b) * 32 + 16;  y = BuildingEntranceY(b) * 32 + 16;
                return;
            }
        if (c.type == CMD_ATTACK && CommandPos(c, x, y)) {
            x = x - x % 32 + 16;  y = y - y % 32 + 16;
            return;
        }
    }
    x = m_x;  y = m_y;
}

void CMobileUnit::StartCommand(const Command& c)
{
    switch (c.type) {
    case CMD_MOVE:
        m_attack.kind = 0;  m_attackSticky = false;    // a move cancels the attack target
        if (m_type == 0x28) EngineerClear();
        m_engGuard = NULL;
        OrderMove(c.x, c.y);
        break;
    case CMD_ATTACK:
        m_engGuard = NULL;
        // stop the current move at the cell the unit is entering; the chase
        // drives on if the target is out of range
        if (m_order == 1) OrderMove(m_nextCx * 32 + 16, m_nextCy * 32 + 16);
        OrderAttack(c.target, c.force, true);
        break;
    default: {
        CBuilding* b = CommandBuilding(c);
        if (!b) break;
        m_attack.kind = 0;  m_attackSticky = false;
        m_engGuard = c.type == CMD_REPAIR ? b : NULL;
        EngineerOrder(b, c.type == CMD_REPAIR ? ENG_REPAIR : c.type == CMD_UPGRADE ? ENG_UPGRADE : ENG_CAPTURE,
                      false);
        break;
    }
    }
}

bool CMobileUnit::CommandDone(const Command& c) const
{
    switch (c.type) {
    case CMD_MOVE:
        return m_order == 0;
    case CMD_ATTACK:
        if (!TargetUnit(c.target) && !TargetBuilding(c.target)) return true;   // destroyed
        if (c.target.kind == 2 && (!m_hasGfx || !ProjectileCanHitBuilding(m_projKind)))
            return m_chaseDone && !m_order;            // can't shoot it (anti-air): drive there only
        return m_attack.kind != c.target.kind || m_attack.player != c.target.player ||
               m_attack.slot != c.target.slot;        // dropped
    default:
        return m_engAction == ENG_NONE || !CommandBuilding(c) || m_engTarget != c.bld;
    }
}

void CMobileUnit::CommandStep()
{
    while (!m_cmds.empty() && CommandDone(m_cmds.front())) {
        m_cmds.erase(m_cmds.begin());
        if (m_cmds.empty()) break;
        StartCommand(m_cmds.front());
    }
}

void CMobileUnit::IssueCommand(const Command& c, bool queue)
{
    if (m_dead || !m_hasBody) return;
    m_repairAnnounceReady = true;                      // any player command re-arms "repaired"
    if (!queue || m_cmds.empty()) {
        m_cmds.clear();
        m_cmds.push_back(c);
        StartCommand(c);
        // a command that can't run at all (e.g. its target is already gone)
        // leaves the list at once
        CommandStep();
    } else if (m_cmds.size() < MAX_COMMANDS)
        m_cmds.push_back(c);
}
