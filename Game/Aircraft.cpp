// Aircraft.cpp – air strikes, carry-alls and clouds, see Aircraft.h
// Reference: Decompiled/20_AirForces.cpp
#include "Aircraft.h"
#include "SowGlobals.h"
#include "CoreInit.h"
#include "LevelMap.h"
#include "LoadingScreen.h"
#include "Projectile.h"
#include "Building.h"
#include "Unit.h"
#include "InGameUI.h"
#include "Sound.h"
#include "SpritePack.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

CAircraft* g_aircraft[3][MAX_AIRCRAFT];
int        g_aircraftCount[3];
std::vector<CCloud*> g_clouds;
static std::vector<CEffect*> s_airEffects;
static int s_carryallCargo = 0;                        // 0..9, the next carry-all's cargo

// the synchronised random table (here rand(), as in the other files)
static int Rnd(int n) { return n > 0 ? rand() % n : 0; }

// ---------------------------------------------------------------------------
// speed table (built): pixels to move at tick
//  `phase` (0..59) of a second for `speed` px/s. Speeds 1..60 put one step at
//  the ticks trunc(k * 60 / s) - 1, k = 1.. while <= 60; faster speeds add
//  speed / 60 to every tick.
// ---------------------------------------------------------------------------
static BYTE s_speedBase[61][60];
static bool s_speedReady = false;

int SpeedStep(int speed, int phase)               // also used by the event bar (InGameUI.cpp)
{
    if (!s_speedReady) {
        memset(s_speedBase, 0, sizeof s_speedBase);
        for (int s = 1; s <= 60; ++s) {
            const double step = 60.0 / s;
            for (double t = step; t <= 60.0; t += step) {
                const int i = (int)t - 1;
                if (i >= 0 && i < 60) s_speedBase[s][i] = 1;
            }
        }
        s_speedReady = true;
    }
    if (speed <= 0) return 0;
    phase = ((phase % 60) + 60) % 60;
    const int full = (speed - 1) / 60;                 // table[s] = table[s - 60] + 1 for s > 60
    return full + s_speedBase[speed - full * 60][phase];
}

// ---------------------------------------------------------------------------
// positional sound on the effect channels
//  (volume by the distance from the view centre, pan by x)
// ---------------------------------------------------------------------------
static void AirSound(int slot, int x, int y)
{
    g_Sound.Play(slot, x, y);
}

void AddAirEffect(CEffect* e) { s_airEffects.push_back(e); }

// ===========================================================================
// ===========================================================================
CAircraft::CAircraft()
{
    memset(&m_x, 0, (BYTE*)(&m_startY + 1) - (BYTE*)&m_x);
    m_type = 0;
}

// ===========================================================================
// Init(type, x, y, player)
// ===========================================================================
void CAircraft::Init(int type, int x, int y, int player)
{
    if ((unsigned)player < 3) ++g_playerStats[player][7];   // +0x1C launches
    m_fired = false;

    m_id = (4 << 22) | ((player & 7) << 16) | Rnd(30);
    m_type = type;                                     // +0x28
    m_tx = x;                                          // +0x0C
    m_ty = y;  m_y = y;                                // +0x10 / +0x08
    m_player = player;                                 // +0x20
    m_alt = 200;                                       // +0x14
    m_speed = 120;                                     // +0x24
    m_noseX = 0;                                       // +0x18
    m_frame = 0;  m_frames = 1;  m_animTimer = 0;  m_animDelay = 1000;
    m_frameB = 0; m_framesB = 1; m_timerB = 0;     m_delayB = 1000;
    m_frameC = 0; m_framesC = 1; m_timerC = 0;     m_delayC = 1000;
    m_hover = false;                                   // +0x84
    m_sndIn = m_sndOut = false;                        // +0x8C / +0x8D
    m_drawn = false;

    // flies in from the far side of the target
    if (x > 0x400) { m_dir = 0; m_x = g_mapW * 32 + 400; }
    else           { m_dir = 1; m_x = -400; }
    m_crashTimer = 180;                                // +0x38
    m_smokeTimer = 0;                                  // +0x3C

    switch (type) {
    case AIR_BOMBER:
        m_hp = 480;
        m_frame = 0;  m_frames = 3;  m_animTimer = 0;  m_animDelay = 2;
        m_dropTimer = 4;
        if (m_dir == 0) { m_noseX = -50; m_dropOffX = -45; m_drawX = 70; m_drawY = 20; }
        else            { m_noseX =  50; m_dropOffX =  45; m_drawX = 75; m_drawY = 20; }
        break;
    case AIR_CARRYALL:
        m_hp = 360;
        m_delayB = 2;  m_framesC = 2;
        m_dropTimer = 0;
        m_frame = 0;
        m_framesB = 4;  m_delayC = 4;
        m_tx = m_tx - m_tx % 32 + 16;                  // the middle of the cell
        m_ty = m_ty - m_ty % 32 + 16;
        m_dir = 0;  m_x = g_mapW * 32 + 400;           // always from the right
        m_drawX = 0;  m_drawY = 32;
        if (++s_carryallCargo >= 10) s_carryallCargo = 0;
        m_payload = s_carryallCargo;                   // +0x88
        break;
    case AIR_TRIPLER:
        m_hp = 270;
        m_frame = 0;  m_frames = 10;  m_animTimer = 0;  m_animDelay = 4;
        m_dropTimer = 0;  m_dropState = 0;
        m_drawX = 0;  m_drawY = 0x23;
        break;
    case AIR_FIGHTER:
        m_hp = 8000;
        m_alt = 120;
        m_crashTimer = 0;
        m_dropTimer = 0;
        m_frame = 0;
        m_framesB = 4;  m_delayB = 2;  m_framesC = 2;  m_delayC = 4;
        m_dir = 1;  m_x = -400;                        // always from the left
        m_drawX = 0;  m_drawY = 32;
        m_engineTimer = 1;                             // +0x94: the pass sound is still to come
        break;
    case AIR_METEORS:
        m_x = 1000;  m_y = -8000;                      // never seen
        m_hp = 120;
        m_dropTimer = 60;  m_dropState = 20;
        break;
    }
    m_startX = m_x;  m_startY = m_y;                   // +0x98 / +0x9C
}

// ===========================================================================
// Update: the ticks since the last frame (from the spawn time on
//  the first call, +0xA0/+0xA4 with +0xA8 - here simply this frame's ticks)
// ===========================================================================
bool CAircraft::Update()
{
    const int n = g_ticks < TICK_RING ? g_ticks : TICK_RING;
    for (int t = 0; t < n; ++t) {
        const int phase = g_tickRing[t];
        if (m_hp <= 0 && !CrashStep()) return false;
        bool alive;
        switch (m_type) {
        case AIR_BOMBER:   alive = StepBomber(phase);   break;
        case AIR_CARRYALL: alive = StepCarryall(phase); break;
        case AIR_FIGHTER:  alive = StepFighter();       break;
        case AIR_TRIPLER:  alive = StepTripler();       break;
        case AIR_METEORS:  alive = StepMeteors();       break;
        default:           return false;
        }
        if (!alive) return false;
        if (m_dir == 0) { if (m_x < -400) return false; }          // left the map
        else if (m_x > g_mapW * 32 + 400) return false;
    }
    return true;
}

// ===========================================================================
// bomber: engine sound every 9 ticks, slows down near the
//  target, bombs every 4..5 ticks while the drop point is within 150 px
// ===========================================================================
bool CAircraft::StepBomber(int phase)
{
    if (m_engineTimer > 9) m_engineTimer = 9;
    if (--m_engineTimer <= 0) {
        m_engineTimer = 9;
        AirSound(SFX_HERCULES, m_x, m_y - m_alt);              // hercules
    }
    if (--m_animTimer < 0) {
        m_animTimer = m_animDelay;
        if (++m_frame >= m_frames) m_frame = 0;
    }
    const int d = abs(m_x - m_tx);
    int slow = 0;
    if (d < 190) slow = 15;
    if (d < 180) slow = 30;
    if (d < 170) slow = 40;
    if (d < 160) slow = 50;
    if (d < 150) slow = 60;
    const int step = SpeedStep(m_speed - slow, phase);
    m_x += m_dir ? step : -step;
    if (m_hp > 0 && abs(m_x + m_dropOffX - m_tx) < 150 && --m_dropTimer <= 0)
        Drop(0);
    return true;
}

// ===========================================================================
// carry-all: comes down to the target (altitude = distance
//  while 40..200 px), tilts (frames 1..4), lands the cargo within 5 px
// ===========================================================================
bool CAircraft::StepCarryall(int phase)
{
    if (--m_timerB < 0) {
        m_timerB = m_delayB;
        if (++m_frameB >= m_framesB) m_frameB = 0;
    }
    if (--m_timerC < 0) {
        m_timerC = m_delayC;
        if (++m_frameC >= m_framesC) m_frameC = 0;
    }
    const int d = abs(m_x - m_tx);
    const int slow = d < 120 ? 0x77 - d : 0;
    if (d < 200 && d > 40) m_alt = d;
    m_frame = 0;
    if (m_tx <= m_x) {                                 // still coming
        if (d < 190) m_frame = 1;
        if (d < 175) m_frame = 2;
        if (d < 160) m_frame = 3;
        if (d < 145) m_frame = 4;
        if (m_frame && !m_sndIn) {
            m_sndIn = true;
            AirSound(SFX_CARRYALL_LAND, m_x, m_y - m_alt);          // carryall land
        }
    } else {                                           // leaving
        if (d < 190) m_frame = 1;
        if (d < 180) m_frame = 2;
        if (d < 170) m_frame = 3;
        if (d < 160) m_frame = 4;
        if (m_alt > 45 && !m_sndOut) {
            m_sndOut = true;
            AirSound(SFX_CARRYALL_LAND, m_x, m_y - m_alt);
        }
    }
    const int step = SpeedStep(m_speed - slow, phase);
    m_x += m_dir ? step : -step;
    if (m_type == AIR_CARRYALL && d < 5 && m_dropTimer <= 0)
        Drop(0);
    return true;
}

// ===========================================================================
// tripler: moves every 5th tick (10 px, less near the target)
//  hovers over it (+0x84) until the six shots are fired, then leaves at 2 px
// ===========================================================================
bool CAircraft::StepTripler()
{
    if (--m_animTimer < 0) {
        m_animTimer = m_animDelay;
        const int d = abs(m_x - m_tx);
        int step = 10;
        if (d < 170) step = 9;
        if (d < 150) step = 8;
        if (d < 130) step = 7;
        if (d < 110) step = 6;
        if (d < 90)  step = 5;
        if (d < 70)  step = 4;
        if (d < 50)  step = 3;
        if (d < 14)  step = 2;
        if (d < 7) {
            if (m_dropState < 100) { step = 0; m_hover = true; }
            else step = 2;
        }
        m_x += m_dir ? step : -step;
        if (++m_frame >= m_frames) m_frame = 0;
    }
    if (m_hover && m_hp > 0) {
        if (m_dropTimer > 0) --m_dropTimer;
        else Drop(m_frame);
    }
    return true;
}

// ===========================================================================
// fighter: 12 px per tick to the right, two smoke puffs per
//  tick, the pass sound once just before it comes into view, two missile
//  pairs (at 226 and 182 px before the target)
// ===========================================================================
bool CAircraft::StepFighter()
{
    m_x += 12;
    if (m_engineTimer && m_x > g_scrollX - 400 && m_x < g_scrollX) {
        AirSound(SFX_STIHAC, -1, -1);                        // stihac
        m_engineTimer = 0;
    }
    for (int k = 0; k < 2; ++k) {                      // fighter_smoke 7..0xB1, 1 tick, added, type 9
        CEffect* e = new CEffect;
        const int y = Random(4) + (m_y - m_alt) + 0x1A;
        const int x = Random(4) + m_x - (k == 0 ? 0x54 : 0x5A);
        e->Init(x, y, 1, g_spr_fighter_smoke, 7, 0xB2, 1, true);
        e->m_type = 9;
        AddAirEffect(e);
    }
    if (m_dropTimer <= 0 && m_x >= m_tx - 0xE2) Drop(0);
    if (m_dropTimer <= 5000 && m_x >= m_tx - 0xB6) Drop(-5);
    if (m_x >= m_tx - 0xCE && m_dropTimer <= 0) Drop(0);
    return true;
}

// ===========================================================================
// meteors: one meteor every 25 ticks, 20 in all
// ===========================================================================
bool CAircraft::StepMeteors()
{
    if (--m_dropTimer < 0) {
        m_dropTimer = 24;
        Drop(0);
        if (--m_dropState <= 0) return false;
    }
    return true;
}

// ===========================================================================
// hp <= 0: e_air2 explosions on the body every 30..34 ticks
//  (sound 0x17), after +0x38 ticks three sounds and four explosions, the
//  player's stats +0x20 (aircraft lost) and false (removed)
// ===========================================================================
static void CrashExplosion(int x, int y, int delay, int rx, int ry)
{
    CEffect* e = new CEffect;                          // e_air2 0..0x33, added
    const int oy = (2 * Rnd(2) - 1) * Rnd(ry);
    const int ox = (2 * Rnd(2) - 1) * Rnd(rx);
    e->Init(x + ox, y + oy, delay, g_spr_e_air2, 0, 0x34, 1, true);
    e->m_type = g_bHighDetail ? 6 : 7;
    AddAirEffect(e);
}

bool CAircraft::CrashStep()
{
    if (--m_smokeTimer <= 0) {
        m_smokeTimer = Rnd(5) + 30;
        g_Sound.PlayExplosion(SFX_EXPL_AIRUNIT, m_x, m_y - m_alt);
        if (Rnd(4) == 0) CrashExplosion(m_x, m_y - m_alt, 2, 100, 50);
        else             CrashExplosion(m_x, m_y - m_alt, 2, 60, 30);
    }
    if (--m_crashTimer > 0) return true;
    for (int k = 0; k < 3; ++k)                        // +-30 % pitch
        g_Sound.PlayExplosion(SFX_EXPL_AIRUNIT, m_x, m_y - m_alt, true);
    for (int k = 0; k < 4; ++k) CrashExplosion(m_x, m_y - m_alt, 4, 100, 50);
    if ((unsigned)m_player < 3) ++g_playerStats[m_player][8];   // +0x20 aircraft lost
    return false;
}

// ===========================================================================
// Drop(arg)
//    tripler: shot sequence +0x74 0 -> 2 -> 4 -> 1 -> 3 -> 5 -> 0x457 (done,
//      leaves), each on body frame 0 or 6: kind 0x11 straight down from the
//      offset, sound 0x45; pause 3 (state 4: 13) animation delays
//    bomber: kind 0x12 bomb, 110, falls 45 px forward, next in 4..5 ticks
//    carry-all: lands the cargo, +0x70 = 600 (once)
//    meteors: kind 0x18 / 0x19, 500, from 300 right / 400 up, within 150 px
//    fighter: two kind 0x1A missiles, 150, 204 px ahead; +0x70 += 5000
//  Projectiles are only made on the machine that owns the game
// (network not reconstructed: always).
// ===========================================================================
void CAircraft::Drop(int arg)
{
    if (m_type == AIR_TRIPLER) {
        int ox = 0, oy = 0;
        bool fire = true;
        switch (m_dropState) {
        case 0: if (arg != 0) { fire = false; break; } m_dropState = 2;  ox = -0x50; oy = -0x37; m_dropTimer = 3 * m_animDelay; break;
        case 1: if (arg != 6) { fire = false; break; } m_dropState = 3;  ox = -0x6D; oy = 9;     m_dropTimer = 3 * m_animDelay; break;
        case 2: if (arg != 0) { fire = false; break; } m_dropState = 4;  ox = -0x17; oy = 0x53;  m_dropTimer = 3 * m_animDelay; break;
        case 3: if (arg != 6) { fire = false; break; } m_dropState = 5;  ox = 0x45;  oy = 0x42;  m_dropTimer = 3 * m_animDelay; break;
        case 4: if (arg != 0) { fire = false; break; } m_dropState = 1;  ox = 0x60;  oy = -0x1E; m_dropTimer = 13 * m_animDelay; break;
        case 5: if (arg != 6) { fire = false; break; } m_dropState = 0x457; m_hover = false; ox = 0x29; oy = -0x48; break;
        default: fire = false; break;
        }
        if (!fire) return;
        m_fired = true;
        const int x = m_x + m_drawX + ox;
        CProjectile* p = new CProjectile;
        p->Init(0x11, 0, x, m_y - m_alt + m_drawY + oy + 0x14, x, m_y + m_drawY + oy, m_player);
        AddProjectile(p, 0, -1, -1);
        AirSound(SFX_TRIPLER_FIRE, x, m_y - m_alt + m_drawY + oy + 0x14);   // tripler fire
        return;
    }
    m_fired = true;
    if (m_type == AIR_BOMBER) {
        m_dropTimer = Rnd(2) + 4;
        const int dx = Rnd(0x1A) - 0x0D;
        const int dy = Rnd(0x28) - 0x14;
        CProjectile* p = new CProjectile;
        p->Init(0x12, 0x6E, m_x + dx, m_y - m_alt + dy, m_x + m_dropOffX + dx, m_y + dy, m_player);
        p->m_sparkN = m_dir;                           // +0x268C: bomba_l / bomba_r
        AddProjectile(p, 0, -1, -1);
    }
    if (m_type == AIR_CARRYALL) {
        m_dropTimer = 600;
        LandUnits(m_tx / 32, m_ty / 32);
    }
    if (m_type == AIR_METEORS) {
        const int dx = Rnd(300) - 150;
        const int dy = Rnd(300) - 150;
        const int kind = Rnd(2) ? 0x18 : 0x19;         // meteor_medium / meteor_small
        CProjectile* p = new CProjectile;
        // NOT original (was +300 right / 400 up): start a full map width right and
        // a full map height up, so the spawn point is never on screen.
        // Clamped so the path fits the projectile's path buffer (one point per px).
        const int offX = (std::min)(g_mapW * 32, MAX_PATH_INTS / 2 - 200);
        const int offY = (std::min)(g_mapH * 32, MAX_PATH_INTS / 2 - 200);
        p->Init(kind, 500, m_tx + dx + offX, m_ty + dy - offY, m_tx + dx, m_ty + dy, m_player);
        AddProjectile(p, 0, -1, -1);
    }
    if (m_type == AIR_FIGHTER) {
        m_dropTimer += 5000;
        const int x = m_x + m_drawX;
        CProjectile* p = new CProjectile;
        p->Init(0x1A, 150, x - 4, m_y - m_alt + m_drawY - 10, x + 0xCC, m_y + m_drawY - 0x28, m_player);
        AddProjectile(p, 0, -1, -1);
        p = new CProjectile;
        p->Init(0x1A, 150, x, m_y - m_alt + m_drawY + 10, x + 0xCC, m_y + m_drawY - 0x14, m_player);
        AddProjectile(p, 0, -1, -1);
    }
}

// ===========================================================================
// LandUnits(cx, cy): up to six units on the cells
//  (cx-1..cx+1) x (cy..cy+1), column by column; a cell is skipped when the
//  ground layer, the byte layer (map +0x2C0CC) or a
//  unit is on it. Cargo by +0x88, land 1
// always gets cargo 0.
// ===========================================================================
static const int kCargo[18][6] = {
    {  7,  7,  7,  7, 10, 10 },   //  0
    {  2,  2,  2,  2, -1, -1 },   //  1
    {  8,  8, 11, 11, -1, -1 },   //  2
    {  4,  4,  7,  7, 13, 13 },   //  3
    {  5,  8, 13, 11, -1, -1 },   //  4
    {  1,  1,  1,  1,  1,  1 },   //  5
    {  4,  4, 13, 13,  8,  8 },   //  6
    { 10, 10, 10, 10, 14, 14 },   //  7
    {  7,  7,  4,  4,  2,  2 },   //  8
    {  1,  1,  1,  1,  5,  5 },   //  9
    {  6,  6,  9,  9, 12, 12 },   // 10
    {  8,  8,  8,  8, 14, 14 },   // 11
    {  7,  7,  4,  4, 10, 10 },   // 12
    {  1,  1,  1,  1, -1, -1 },   // 13
    { 13, 13, 13, 13, -1, -1 },   // 14
    {  7,  7,  4,  4, 13, 13 },   // 15
    {  8,  8, 11, 11, 14, 14 },   // 16
    { 0x29, 0x29, -1, -1, -1, -1 }, // 17
};

void CAircraft::LandUnits(int cx, int cy)
{
    int cargo = m_payload;
    if (g_lastLevel == 1) cargo = 0;
    else if ((unsigned)cargo > 17) { m_payload = 1; cargo = 0; }   // (+0x88 = 1)
    const int* types = kCargo[cargo];
    int k = 0;
    for (int dx = -1; dx <= 1; ++dx)
        for (int dy = 0; dy <= 1; ++dy, ++k) {
            const int type = types[k];
            if (type == -1) continue;
            const int x = cx + dx, y = cy + dy;
            if (x < 0 || y < 0 || x >= MAP_MAX || y >= MAP_MAX) continue;   // NOT original
            if (g_Map.m_ground[x][y] != 0) continue;
            if (g_Map.m_b1[x][y] != 0) continue;
            if (g_gridGround1[x * MAP_MAX + y] != 0) continue;
            CreateUnitObject(x, y, m_player, type);
        }
}

// ===========================================================================
// shadow (with pixels) at the ground point
// ===========================================================================
void CAircraft::DrawShadow(WORD* bits, int pitch)
{
    SowFrame f = NULL;
    switch (m_type) {
    case AIR_BOMBER:   f = (m_dir ? g_spr_bomber_r : g_spr_bomber_l)[m_frame % 10]; break;
    case AIR_CARRYALL: f = g_spr_carryall[m_frame % 20]; break;
    case AIR_TRIPLER:  f = g_spr_tripler[m_frame % 10];  break;
    case AIR_FIGHTER:  f = g_spr_fighter[0];             break;
    }
    if (f) DrawSpriteShadow(m_x + m_drawX, m_y + m_drawY, f, bits, pitch, true);
}

// ===========================================================================
// sprite at (x + drawX, y + drawY - alt)
//  carry-all: the down-jets (carryAll_down, added, 3 px higher) on frame 4
//  unless right over the target, the body, the rear jets (carryAll_rear,
//  added) unless within -2..+15 px of the target
// ===========================================================================
void CAircraft::Draw(WORD* bits, int pitch)
{
    const int x = m_x + m_drawX, y = m_y + m_drawY - m_alt;
    switch (m_type) {
    case AIR_BOMBER:
        DrawSprite(x, y, false, (m_dir ? g_spr_bomber_r : g_spr_bomber_l)[m_frame % 10], bits, pitch);
        break;
    case AIR_CARRYALL:
        if (m_frame == 4 && (m_x < m_tx - 1 || m_x > m_tx + 1))
            DrawSpriteAdd(x, y - 3, false, g_spr_carryall_down[m_frameC % 10], bits, pitch);
        DrawSprite(x, y, false, g_spr_carryall[m_frame % 20], bits, pitch);
        if (m_x < m_tx - 2 || m_x > m_tx + 15)
            DrawSpriteAdd(x, y, false, g_spr_carryall_rear[m_frameB % 10], bits, pitch);
        break;
    case AIR_TRIPLER:
        DrawSprite(x, y, false, g_spr_tripler[m_frame % 10], bits, pitch);
        break;
    case AIR_FIGHTER:
        DrawSprite(x, y, false, g_spr_fighter[0], bits, pitch);
        break;
    }
}

// ===========================================================================
// register: the first empty slot of the owner, else append
// ===========================================================================
int AddAircraft(CAircraft* a)
{
    const int p = a ? a->m_player : -1;
    if ((unsigned)p >= 3) { delete a; return -1; }
    int slot = 0;
    while (slot < g_aircraftCount[p] && g_aircraft[p][slot]) ++slot;
    if (slot >= MAX_AIRCRAFT) { delete a; return -1; }
    g_aircraft[p][slot] = a;
    a->m_id = (4 << 22) | (p << 16) | slot;
    if (slot >= g_aircraftCount[p]) g_aircraftCount[p] = slot + 1;
    return slot;
}

void RemoveAircraft(int p, int slot)
{
    if ((unsigned)p >= 3 || (unsigned)slot >= MAX_AIRCRAFT) return;
    delete g_aircraft[p][slot];
    g_aircraft[p][slot] = NULL;
    while (g_aircraftCount[p] > 0 && !g_aircraft[p][g_aircraftCount[p] - 1])
        --g_aircraftCount[p];
}

CAircraft* LaunchAircraft(int type, int x, int y, int player, int payload, int xShift)
{
    CAircraft* a = new CAircraft;
    a->Init(type, x, y, player);
    if (payload >= 0) a->m_payload = payload;          // +0x88
    a->m_x += xShift;
    if (AddAircraft(a) < 0) return NULL;               // (time, id 0)
    SowLog("Aircraft 0x%X for player %d -> %d,%d", type, player, x, y);
    return a;
}

CAircraft* AircraftAt(int p, int slot)
{
    if ((unsigned)p >= 3 || (unsigned)slot >= MAX_AIRCRAFT) return NULL;
    return g_aircraft[p][slot];
}

// ---------------------------------------------------------------------------
//  Player air strike queue and target markers
// ---------------------------------------------------------------------------
struct AirStrikeOrder { int type, x, y; CAircraft* plane; };   // plane NULL = still queued
static std::vector<AirStrikeOrder> s_airQueue[3];
static int s_airQueueTimer[3];
static const int CURSOR_AIR = 10;                     // cursor variant of the air strike pick

void QueueAirStrike(int type, int x, int y, int player)
{
    if ((unsigned)player >= 3) return;
    s_airQueue[player].push_back({ type, x, y, NULL });
}

void ClearAirStrikeQueue()
{
    for (int p = 0; p < 3; ++p) { s_airQueue[p].clear(); s_airQueueTimer[p] = 0; }
}

static bool AircraftAlive(int p, const CAircraft* a)
{
    for (int i = 0; i < g_aircraftCount[p]; ++i)
        if (g_aircraft[p][i] == a) return true;
    return false;
}

static void UpdateAirQueue(int p)
{
    std::vector<AirStrikeOrder>& q = s_airQueue[p];
    // drop markers of aircraft that fired or are gone
    for (size_t i = 0; i < q.size();) {
        if (q[i].plane && (!AircraftAlive(p, q[i].plane) || q[i].plane->m_fired)) q.erase(q.begin() + i);
        else ++i;
    }
    s_airQueueTimer[p] -= g_ticks;
    if (s_airQueueTimer[p] > 0) return;
    s_airQueueTimer[p] = 0;
    for (AirStrikeOrder& o : q) {
        if (o.plane) continue;
        o.plane = LaunchAircraft(o.type, o.x, o.y, p);
        s_airQueueTimer[p] = AIR_QUEUE_DELAY;
        if (!o.plane) o.plane = (CAircraft*)1;         // list full: marker removed next tick
        break;
    }
}

void DrawAirStrikeMarkers()
{
    const int p = g_curProfile;
    if ((unsigned)p >= 3 || s_airQueue[p].empty()) return;
    const SowFrame f = g_sprCursor[CURSOR_AIR * 8 + (g_cursorFrame & 7)];
    if (!f) return;
    WORD* bits; int pitch; SurfaceDesc sd;
    if (!g_pBackBuffer) return;
    memset(&sd, 0, sizeof sd);
    if (!g_pBackBuffer->Lock(&sd)) return;
    bits = (WORD*)sd.lpSurface;  pitch = sd.lPitch / 2;
    for (const AirStrikeOrder& o : s_airQueue[p]) DrawSprite(o.x, o.y, false, f, bits, pitch);
    g_pBackBuffer->Unlock();
}

void UpdateAircraft(int p)
{
    if ((unsigned)p >= 3) return;
    UpdateAirQueue(p);
    for (int i = 0; i < g_aircraftCount[p] && i < MAX_AIRCRAFT; ++i) {
        CAircraft* a = g_aircraft[p][i];
        if (a && !a->Update()) RemoveAircraft(p, i);
    }
}

void UpdateAirEffects()
{
    for (size_t i = 0; i < s_airEffects.size();) {
        if (!s_airEffects[i]->Update()) {
            delete s_airEffects[i];
            s_airEffects.erase(s_airEffects.begin() + i);
        } else
            ++i;
    }
}

static bool LockBack(WORD*& bits, int& pitch, SurfaceDesc& sd)
{
    if (!g_pBackBuffer) return false;
    memset(&sd, 0, sizeof sd);
    if (!g_pBackBuffer->Lock(&sd)) return false;
    bits = (WORD*)sd.lpSurface;
    pitch = sd.lPitch / 2;
    return true;
}

void DrawAircraftShadows()
{
    WORD* bits; int pitch; SurfaceDesc sd;
    if (!LockBack(bits, pitch, sd)) return;
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < g_aircraftCount[p]; ++i)
            if (CAircraft* a = g_aircraft[p][i]) a->DrawShadow(bits, pitch);
    g_pBackBuffer->Unlock();
}

// clear +0x30, then repeatedly the undrawn one with the smallest
// y (< 5000) is drawn; then the air effects
void DrawAircraft()
{
    WORD* bits; int pitch; SurfaceDesc sd;
    if (!LockBack(bits, pitch, sd)) return;
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < g_aircraftCount[p]; ++i)
            if (CAircraft* a = g_aircraft[p][i]) a->m_drawn = false;
    for (;;) {
        CAircraft* best = NULL;
        int bestY = 5000;
        for (int p = 0; p < 3; ++p)
            for (int i = 0; i < g_aircraftCount[p]; ++i) {
                CAircraft* a = g_aircraft[p][i];
                if (a && !a->m_drawn && a->m_y < bestY) { bestY = a->m_y; best = a; }
            }
        if (!best) break;
        best->Draw(bits, pitch);
        best->m_drawn = true;
    }
    for (CEffect* e : s_airEffects) e->Draw(bits, pitch);
    g_pBackBuffer->Unlock();
}

void FreeAircraft()
{
    ClearAirStrikeQueue();
    for (int p = 0; p < 3; ++p) {
        for (int i = 0; i < MAX_AIRCRAFT; ++i) {
            delete g_aircraft[p][i];
            g_aircraft[p][i] = NULL;
        }
        g_aircraftCount[p] = 0;
    }
    for (CEffect* e : s_airEffects) delete e;
    s_airEffects.clear();
}

// ===========================================================================
// anti-air search (x, y, &cur, &out, min, max, player)
// ===========================================================================
static int Dist(int dx, int dy) { return (int)sqrt((double)(dx * dx + dy * dy)); }   // fsqrt + _ftol

bool FindAircraftTarget(int x, int y, int rangeMin, int rangeMax, int player,
                        int curPlayer, int curSlot, int& outPlayer, int& outSlot)
{
    const int minPx = rangeMin * 50, maxPx = rangeMax * 50;
    CAircraft* cand[3 * MAX_AIRCRAFT];
    int candP[3 * MAX_AIRCRAFT], candS[3 * MAX_AIRCRAFT], n = 0;
    for (int p = 0; p < 3; ++p) {
        if (p == player) continue;
        for (int i = 0; i < g_aircraftCount[p] && i < MAX_AIRCRAFT; ++i) {
            CAircraft* a = g_aircraft[p][i];
            if (!a || a->m_hp <= 0 || a->m_type == AIR_FIGHTER) continue;
            if (p == curPlayer && i == curSlot) {      // the current target: kept while in range
                const int d = Dist(x - a->m_noseX - a->m_x, y - a->m_y);
                if (d > minPx && d < maxPx) { outPlayer = p; outSlot = i; return true; }
                continue;
            }
            cand[n] = a; candP[n] = p; candS[n] = i; ++n;
        }
    }
    int best = -1, bestD = maxPx + 100;
    for (int k = 0; k < n; ++k) {
        const int d = Dist(x - cand[k]->m_x, y - cand[k]->m_y);
        if (d <= bestD) { bestD = d; best = k; }
    }
    if (best >= 0 && bestD >= minPx && bestD <= maxPx) {
        outPlayer = candP[best]; outSlot = candS[best];
        return true;
    }
    outPlayer = outSlot = -1;
    return false;
}

void DamageAircraft(int p, int slot, int value)
{
    if (CAircraft* a = AircraftAt(p, slot)) a->m_hp -= value;
}

bool AircraftStats(int type, int& hp, int& speed)
{
    if (type < AIR_BOMBER || type > AIR_METEORS) return false;
    static const int kHp[5] = { 480, 360, 8000, 270, 120 };
    hp = kHp[type - AIR_BOMBER];
    speed = 120;                                       // +0x24 for every type
    return true;
}

// ===========================================================================
//  Clouds
// ===========================================================================
CCloud::CCloud() { Spawn(); }

void CCloud::Spawn()
{
    m_x = Random(400) - 800;
    m_y = Random((WORD)(g_mapH * 32 - 200)) + 100;
    m_speed = Random(30) + 10;
    m_frame = Random(5);
}

void CCloud::Scatter()
{
    m_x = Random((WORD)((g_mapW + 25) * 32)) - 400;
    m_y = Random((WORD)(g_mapH * 32));
}

bool CCloud::Move()
{
    const int n = g_ticks < TICK_RING ? g_ticks : TICK_RING;
    for (int t = 0; t < n; ++t)
        m_x += SpeedStep(m_speed, g_tickRing[t]);
    return m_x <= (g_mapW + 25) * 32;
}

// the cloud frame subtracted at a
// quarter strength (depth flag 0: no mask test)
void CCloud::DrawShadow(WORD* bits, int pitch)
{
    DrawSpriteSubtract(m_x + 100, m_y, g_spr_clouds[m_frame % 10], bits, pitch, false);
}

void CCloud::Draw(WORD* bits, int pitch)               // added, 200 px higher
{
    DrawSpriteAdd(m_x, m_y - 200, false, g_spr_clouds[m_frame % 10], bits, pitch);
}

void SetCloudLevel(int level)
{
    if (level == 0) { FreeClouds(); return; }
    int want = 0;
    switch (level) {
    case 1: want = 13; break;
    case 2: want = 32; break;
    case 3: want = 45; break;
    case 4: want = 70; break;
    }
    int have = (int)g_clouds.size();
    if (want > have) {
        for (int k = want - have; k > 0; --k) {
            CCloud* c = new CCloud;
            c->Scatter();
            g_clouds.push_back(c);
        }
    } else {
        for (int k = have - want; k > 0; --k) {        // random ones go
            const int i = Random((WORD)g_clouds.size());
            delete g_clouds[i];
            g_clouds.erase(g_clouds.begin() + i);
        }
    }
}

void UpdateClouds()
{
    for (CCloud* c : g_clouds)
        if (!c->Move()) c->Spawn();
}

void DrawCloudShadows()
{
    WORD* bits; int pitch; SurfaceDesc sd;
    if (g_clouds.empty() || !LockBack(bits, pitch, sd)) return;
    for (CCloud* c : g_clouds) c->DrawShadow(bits, pitch);
    g_pBackBuffer->Unlock();
}

void DrawClouds()
{
    WORD* bits; int pitch; SurfaceDesc sd;
    if (g_clouds.empty() || !LockBack(bits, pitch, sd)) return;
    for (CCloud* c : g_clouds) c->Draw(bits, pitch);
    g_pBackBuffer->Unlock();
}

void FreeClouds()
{
    for (CCloud* c : g_clouds) delete c;
    g_clouds.clear();
}

// savegame (CGameFrame::Serialize): DWORD
#include "SaveArchive.h"
int& CarryallCargoRef() { return s_carryallCargo; }
