// Projectile.cpp – projectiles and effect sprites, see Projectile.h
#include "Projectile.h"
#include "Renderer.h"
#include "SowGlobals.h"
#include "LoadingScreen.h"
#include "SpritePack.h"
#include "LevelMap.h"
#include "Building.h"
#include "Unit.h"
#include "Sound.h"
#include "Aircraft.h"
#include <math.h>
#include <algorithm>

extern int g_70D728, g_70D72C;                        // per-player values (Script.cpp)

CProjectile* g_projectiles[3][MAX_PROJECTILES];
int          g_projectileCount[3];
std::vector<CEffect*> g_effects;
int   g_advancerSparks = 0;
float g_advancerSparkTime = 1.f;

static const Gfx::Color kTrailColor = { 0, 0, 0, 0.5f };   // missile / shell trail: black, opacity of a fresh puff

static int RandN(int n) { return n > 0 ? rand() % n : 0; }
extern SowFrame g_menuLights[50];                      // 001_lights.tsp (MainMenu.cpp)

// ===========================================================================
//  Debris trajectories (kinds 0x0D / 0x0E), made once: 200 paths
//  each a Bresenham line from (0, 0) to (rand(300) - 150, rand(300) - 150) as
//  x, y pairs (800 shorts each, at most 0x640 ints), its length in
//  ints and a height per point (400 shorts each)
//  rand(3) == 0 -> i - i*i/n, else 2i - 2i*i/n (n points); y is raised by it.
// ===========================================================================
enum { DEBRIS_PATHS = 200, DEBRIS_PTS = 400 };
static short s_debrisXY[DEBRIS_PATHS][DEBRIS_PTS * 2];
static short s_debrisH[DEBRIS_PATHS][DEBRIS_PTS];
static short s_debrisLen[DEBRIS_PATHS];
static bool  s_debrisReady = false;

static void BuildDebrisPaths()
{
    for (int r = 0; r < DEBRIS_PATHS; ++r) {
        const int tx = RandN(300) - 150, ty = RandN(300) - 150;
        const int sx = tx < 0 ? -1 : 1, sy = ty < 0 ? -1 : 1;
        const int ax = abs(tx), ay = abs(ty);
        int x = 0, y = 0, n = 0;
        short* xy = s_debrisXY[r];
        if (ax > ay) {
            int d = 2 * ay - ax;
            while (x != tx && n < DEBRIS_PTS * 2) {
                x += sx;
                if (d < 0) d += 2 * ay; else { y += sy; d += 2 * (ay - ax); }
                xy[n++] = (short)x;  xy[n++] = (short)y;
            }
        } else {
            int d = 2 * ax - ay;
            while (y != ty && n < DEBRIS_PTS * 2) {
                y += sy;
                if (d < 0) d += 2 * ax; else { x += sx; d += 2 * (ax - ay); }
                xy[n++] = (short)x;  xy[n++] = (short)y;
            }
        }
        s_debrisLen[r] = (short)n;
        const int pts = n / 2;
        const bool low = RandN(3) == 0;
        for (int i = 0; i < pts; ++i) {
            const int h = low ? i - i * i / pts : 2 * i - 2 * i * i / pts;
            xy[2 * i + 1] = (short)(xy[2 * i + 1] - h);
            s_debrisH[r][i] = (short)h;
        }
    }
    s_debrisReady = true;
}

// ===========================================================================
// Init(kind, value, sx, sy, tx, ty, player)
//  Defaults, then a switch on kind - 1 (jumps, 35 entries). Only the
//  cases of the kinds the turrets fire are filled in; the rest keep the default
//  case (speed 1800).
// ===========================================================================
void CProjectile::Init(int kind, int value, int sx, int sy, int tx, int ty, int player)
{
    m_kind = kind;                                     // +0x2658
    m_value = value;                                   // +0x2660
    m_sx = sx;  m_sy = sy;                             // +0x269C / +0x26A0
    m_tx = tx;  m_ty = ty;                             // +0x26A4 / +0x26A8
    m_skip = 0;                                        // +0x26AC
    m_player = player;                                 // +0x266C
    m_trailTimer = 100;                                // +0x264C
    m_animTimer = 1;   m_animDelay = 1000;             // +0x2678 / +0x267C
    m_frame = 0;       m_frames = 1;                   // +0x2670 / +0x2674
    m_targetKind = 0;  m_targetPlayer = m_targetSlot = -1;   // +0x2688
    m_dir = 0;  m_height = 0;  m_pathIdx = m_pathLen = 0;
    m_stepAcc = 0;
    m_sparkN = 0;                                      // +0x268C
    m_class = -1;                                      // +0x265C
    m_set = 0;                                         // +0x2680 (left as it was by the original's Init)
    m_ringAcc = m_ringIdx = 0;
    memset(m_arc, 0, sizeof m_arc);

    // (kind - 1, 35 entries); the start sounds are
    // not positional here
    switch (kind) {
    case 1:                                            // 2AA missile
        m_speed = 360;  m_trailTimer = 8;
        break;
    case 2:                                            // tur_05 rocket, starts 0..4 points in
        m_speed = 180;  m_trailTimer = 8;
        m_skip = RandN(5);
        break;
    case 11:                                           // tur_03 plasma
        m_speed = 210;
        m_animTimer = 1;  m_animDelay = 5;  m_frame = 0;  m_frames = 4;
        break;
    case 3:  m_speed = 180; m_trailTimer = 8; break;   // 1A shell
    case 4:  m_speed = 120; m_trailTimer = 8; break;   // 2A / 3A shell
    case 8: case 9: m_speed = 180; m_trailTimer = 6; break;   // flamer
    case 10:
        m_speed = 60;  m_animTimer = 1;  m_animDelay = 4;  m_frame = 0;  m_frames = 4;
        break;
    case 12:
        m_speed = 180; m_animTimer = 1;  m_animDelay = 10; m_frame = 0;  m_frames = 3;
        break;
    case 27: m_speed = 600; m_trailTimer = 5; break;   // 1S / 5W1
    case 28:                                           // 2S, sound 8 at the start
        m_speed = 600; m_trailTimer = 5;
        m_animTimer = 1; m_animDelay = 2; m_frame = 0; m_frames = 0x13;
        g_Sound.Play(SFX_SPECIAL_02, sx, sy, true);    // (slot, x, y, 1, 0)
        break;
    case 29:                                           // 3S, sound 9 at the start
        m_speed = 300; m_trailTimer = 5;
        g_Sound.Play(SFX_SPECIAL_03, sx, sy, true);
        break;
    case 30: m_speed = 300; m_trailTimer = 5; break;   // 5W5
    case 31:                                           // advancer, sound 0x38 at the start
        m_speed = 600; m_trailTimer = 2;
        m_sparkN = (player != 0) ? 3 : 1;              // +0x268C: the trail set bodky_r + n * 20
        g_Sound.Play(SFX_TT_FIRE, sx, sy, true);
        break;
    case 34: m_speed = 210; break;                     // 5W3
    case 35:                                           // the NAB's blast
        m_speed = 100;
        m_ringAcc = 20;                                // +0x26C4
        m_ringIdx = 0;                                 // +0x26C8
        break;
    // air strike payloads (Aircraft.cpp): +0xC0 holds the ground line ty, where
    // the shadow is drawn
    case 0x11:                                         // tripler shot
        m_speed = 360;  m_height = ty;
        break;
    case 0x12:                                         // bomb (speeds up, Update)
        m_speed = 30;  m_height = ty;  m_frame = 0;
        break;
    case 0x18: case 0x19:                              // meteor medium / small
        m_speed = 500;                                 // NOT original (was 240): px per second
        m_animTimer = 1;  m_animDelay = 2;  m_frame = 0;  m_frames = 0x10;
        m_height = ty;  m_trailTimer = 0;
        break;
    case 0x1A:                                         // fighter missile
        m_speed = 150;
        m_animTimer = 1;  m_animDelay = 2;  m_frame = 0;  m_frames = 8;
        m_height = ty;
        break;
    case 13:                                           // wreck piece (wreck_bu1 / _bu2)
        m_animTimer = 1;  m_animDelay = 2;  m_frame = 0;  m_frames = 0x10;
        m_sparkN = RandN(2);                           // +0x268C: which of the two sets (+0x265C = 1)
        m_speed = 30 + RandN(60);
        break;
    case 15: case 16:                                  // a dead unit's gun flying off
        m_animTimer = 1;  m_animDelay = 3;  m_frame = 0;  m_frames = 0x10;
        m_speed = 30;
        break;
    case 0x16:                                         // wreck smoke puff
        m_value = 0;  m_speed = 20;
        m_animTimer = 1;  m_animDelay = 1;  m_frame = 10;  m_frames = 0xB2;
        break;
    case 14:                                           // unseen debris (damage only)
        m_speed = 60 + RandN(30);  m_trailTimer = 3;
        break;
    case 0x13:                                         // repair: 5 blue sparks
        m_speed = 60;  m_sparkN = 5;
        for (int i = 0; i < m_sparkN; ++i) {
            m_sparkX[i] = RandN(30) - 15;  m_sparkY[i] = RandN(20) - 10;  m_sparkF[i] = RandN(3);
        }
        break;
    case 0x14:                                         // upgrade: 2 sparks, yellow trail
        m_speed = 60;  m_trailTimer = 2;  m_sparkN = 2;
        for (int i = 0; i < m_sparkN; ++i) {
            m_sparkX[i] = RandN(20) - 10;  m_sparkY[i] = RandN(20) - 10;  m_sparkF[i] = 0;
        }
        break;
    case 0x15:                                         // capture: a red column of 12
        m_speed = 60;  m_sparkN = 12;
        for (int i = 0; i < m_sparkN; ++i) {
            m_sparkX[i] = 0;  m_sparkY[i] = -i;  m_sparkF[i] = RandN(2);
        }
        m_skip = 5;                                    // +0x26AC (+0xA8..+0xB0 = 0, 4, 0)
        break;
    case 0x20:                                         // main-menu light (001_lights)
        m_speed = 720 + RandN(120);                    // 0x2D0 + rand(0x78) points per second
        m_trailTimer = 4;                              // a trail dot every 4 points (Update)
        break;
    case 0x21:                                         // load/save screen light (heavylaser[0])
        m_speed = 0x168;  m_animTimer = 1;  m_animDelay = 4;  m_frame = 0;  m_frames = 1;
        break;
    default:                                           // (6 tur_02, 7 tur_01: bullets)
        m_speed = 1800;
        break;
    }
    m_trailDelay = m_trailTimer;                       // +0x2650
    m_x = sx;  m_y = sy;                               // +0x04 / +0x08
}

// ===========================================================================
// path(sx, sy, tx, ty, skip): Bresenham line, every point after the
//  start, at most 0x640 ints. Kind 1 takes its direction.
//  Kinds 2 and 3 fly an arc: point i of n is raised by i - i*i/n (kept at +0xC4).
//  (Kinds 4, 13..16 have their own curves / random paths, not reconstructed.)
// ===========================================================================
static int GetDir32(int x1, int y1, int x2, int y2)
{
    double a = atan2((double)(y1 - y2), (double)(x2 - x1)) * 180.0 / 3.14159265358979;
    if (a < 0) a += 360.0;
    int idx = (int)((a + 5.625) / 11.25) % 32;
    return ((8 - idx) % 32 + 32) % 32;
}

void CProjectile::BuildPath()
{
    if (m_kind == 13 || m_kind == 14) {                // one of the 200 debris paths
        if (!s_debrisReady) BuildDebrisPaths();
        const int r = RandN(DEBRIS_PATHS);
        const int n = s_debrisLen[r];
        m_pathLen = n;                                 // +0x2648
        m_pathIdx = (n > 2 * m_skip) ? 2 * m_skip : 0; // +0x2644
        for (int i = 0; i < n / 2; ++i) {
            m_arc[i] = s_debrisH[r][i];                // +0xC4
            m_path[2 * i] = m_sx + s_debrisXY[r][2 * i];
            m_path[2 * i + 1] = m_sy + s_debrisXY[r][2 * i + 1];
        }
        if (n > 0) { m_x = m_path[m_pathIdx]; m_y = m_path[m_pathIdx + 1]; }
        else       { m_x = m_sx;  m_y = m_sy; }
        return;
    }
    if (m_kind == 1)
        m_dir = GetDir32(m_sx, m_sy, m_tx, m_ty);
    int x = m_sx, y = m_sy, n = 0;
    int dx = abs(m_tx - x), dy = abs(m_ty - y);
    int stx = m_tx < x ? -1 : 1, sty = m_ty < y ? -1 : 1;
    if (dx > dy) {
        int err = 2 * dy - dx;
        while (x != m_tx && n < MAX_PATH_INTS) {
            x += stx;
            if (err >= 0) { y += sty; err += 2 * (dy - dx); } else err += 2 * dy;
            m_path[n++] = x;  m_path[n++] = y;
        }
    } else {
        int err = 2 * dx - dy;
        while (y != m_ty && n < MAX_PATH_INTS) {
            y += sty;
            if (err >= 0) { x += stx; err += 2 * (dx - dy); } else err += 2 * dx;
            m_path[n++] = x;  m_path[n++] = y;
        }
    }
    m_pathLen = n;                                     // +0x2648
    if (m_kind == 4) {                                 // higher arc, * 20 / 13
        int pts = n / 2;
        for (int i = 0; i < pts; ++i) {
            int h = (i - i * i / pts) * 20 / 13;
            m_path[2 * i + 1] -= h;
            m_arc[i] = h;
        }
    }
    if (m_kind == 15 || m_kind == 16) {                // a high throw, 4 * (i - i * i / n)
        int pts = n / 2;
        for (int i = 0; i < pts; ++i) {
            int h = 4 * i - 4 * i * i / pts;
            m_path[2 * i + 1] -= h;
            m_arc[i] = h;
        }
    }
    if (m_kind == 2 || m_kind == 3) {
        int pts = n / 2;
        for (int i = 0; i < pts; ++i) {
            int h = i - i * i / pts;
            m_path[2 * i + 1] -= h;
            m_arc[i] = h;
        }
    }
    m_pathIdx = (n > 2 * m_skip) ? 2 * m_skip : 0;     // +0x2644
    if (n > 0) {
        m_x = m_path[m_pathIdx];
        m_y = m_path[m_pathIdx + 1];
    } else {
        m_x = m_tx;  m_y = m_ty;
    }
}

// ===========================================================================
// Update. The number of path points to move this frame is the
//  sum of the speed table (built: speed / 60 per tick
//  spread over the 60 ticks of a second) over the ticks elapsed, read at the
//  global tick position. Here a remainder accumulator
//  gives the same count per second (NOT the original bookkeeping).
// ===========================================================================
bool CProjectile::Update()
{
    m_stepAcc += m_speed * g_ticks;
    int steps = m_stepAcc / 60;
    m_stepAcc %= 60;
    // (no early return when steps == 0: the animation below runs every tick)
    if (m_kind == 0x23)                                // the NAB's blast doesn't fly
        return NabBlastStep(steps);
    if (m_kind == 0x12) m_speed += steps;              // the bomb falls faster and faster

    for (int s = 0; s < steps; ++s) {
        if (m_kind == 2 || m_kind == 3 || m_kind == 4 || m_kind == 13 || m_kind == 15 || m_kind == 16)
            m_height = m_arc[m_pathIdx / 2];           // +0xC0
        if (m_pathIdx + 1 >= m_pathLen) return false;  // end of the path: impact
        m_x = m_path[m_pathIdx++];
        m_y = m_path[m_pathIdx++];
        if (m_pathIdx >= m_pathLen) return false;

        if (m_kind == 1 && --m_trailTimer <= 0) {      // missile smoke every 4 points
            m_trailTimer = m_trailDelay / 2;
            CEffect* e = new CEffect;
            e->Init(m_x + RandN(4) - 1, m_y + RandN(4) - 1, 1, g_spr_missilesmoke, 0, 0x20, 1, true);
            e->m_type = 0x0E;
            AddEffect(e);
        }
        if (m_kind == 0x14 && --m_trailTimer <= 0) {   // bodky_y dots left behind
            m_trailTimer = m_trailDelay;
            for (int i = 0; i < m_sparkN; ++i) {
                CEffect* e = new CEffect;
                e->Init(m_x + m_sparkX[i], m_y + m_sparkY[i], 11, g_spr_bodky_y, m_sparkF[i], m_sparkF[i] + 1, 1, true);
                e->m_type = 6;
                AddEffect(e);
            }
        }
        if (m_kind == 0x18 && --m_trailTimer <= 0) {   // meteor_medium_smoke every 10 points
            m_trailTimer = 10;
            CEffect* e = new CEffect;
            const int y = m_y + RandN(10) - 5;
            e->Init(m_x + RandN(10) - 5, y, 2, g_spr_meteor_medium_smoke, 0, 0x2A, 1, true);
            e->m_type = 6;
            AddEffect(e);
        }
        if (m_kind == 0x19 && --m_trailTimer <= 0) {   // meteor_small_smoke every 5 points
            m_trailTimer = 5;
            CEffect* e = new CEffect;
            const int y = m_y + RandN(6) - 3;
            e->Init(m_x + RandN(6) - 3, y, 1, g_spr_meteor_small_smoke, 0, 0x2A, 1, true);
            e->m_type = 6;
            AddEffect(e);
        }
        // the shell smoke: missileSmoke, delay 2, added, type 0x0E at +-1..2 px;
        // kind 3 every +0x2650 points from frame 4, kind 4 every
        // half of it from frame 0
        if ((m_kind == 3 || m_kind == 4) && --m_trailTimer <= 0) {
            m_trailTimer = (m_kind == 3) ? m_trailDelay : m_trailDelay / 2;
            CEffect* e = new CEffect;
            const int y = m_y + RandN(4) - 1;
            e->Init(m_x + RandN(4) - 1, y, 2, g_spr_missilesmoke, m_kind == 3 ? 4 : 0, 0x20, 1, true);
            e->m_type = 0x0E;
            AddEffect(e);
        }
        // the flamer leaves blast_verysmall 0x10..0x15 (delay 5) behind
        if ((m_kind == 8 || m_kind == 9) && --m_trailTimer <= 0) {
            m_trailTimer = m_trailDelay;
            CEffect* e = new CEffect;
            e->Init(m_x, m_y, 5, g_spr_blast_verysmall, 0x10, 0x16, 1, true);
            e->m_type = 6;
            AddEffect(e);
        }
        // the advancer's shot leaves single dots, bodky_b (player 0)
        // or bodky_g (+0x268C = 1 / 3 sets after bodky_r), frame 0 for 15 ticks
        if (m_kind == 31 && --m_trailTimer <= 0) {
            m_trailTimer = m_trailDelay;
            CEffect* e = new CEffect;
            e->Init(m_x, m_y, 1, m_sparkN == 1 ? g_spr_bodky_b : g_spr_bodky_g, 0, 1, 0x0F, true);
            e->m_type = 6;
            AddEffect(e);
        }
        // kind 27 leaves bodky_b 4..5, three times over
        if (m_kind == 27 && --m_trailTimer <= 0) {
            m_trailTimer = m_trailDelay;
            CEffect* e = new CEffect;
            e->Init(m_x, m_y, 1, g_spr_bodky_b, 4, 6, 3, true);
            e->m_type = 6;
            AddEffect(e);
        }
        // the main-menu light leaves a fading dot every 4 points
        // effect(x, y, delay 1, 001_lights 0..13, once, added), type 6
        if (m_kind == 0x20 && --m_trailTimer <= 0) {
            m_trailTimer = m_trailDelay;
            CEffect* e = new CEffect;
            e->Init(m_x, m_y, 1, g_menuLights, 0, 0x0E, 1, true);
            e->m_type = 6;                             // +0x34
            AddEffect(e);
        }
    }

    for (int t = 0; t < g_ticks; ++t)                  // animation
        if (--m_animTimer <= 0) {
            m_animTimer = m_animDelay;
            if (m_kind == 0x16 && m_frame % 3 == 0) ++m_frame;   // every third frame skipped
            if (++m_frame >= m_frames) {
                m_frame = 0;
                if (m_kind == 0x16 || m_kind == 0x17) return false;   // played once
            }
        }
    return true;
}

// ===========================================================================
//  The ring table: cell offsets around (0, 0) by growing distance, as x, y
//  shorts; [r] is the short index where ring r ends
//  ((0, 0) alone is ring 0, end 2). Built at start-up by 0x004316xx with the
//  distance tables.
//  NOT original: the builder isn't decoded - rings here are the rounded
//  Euclidean distance, each ring ordered by angle.
// ===========================================================================
enum { RING_MAX = 32 };                                // the end of ring 32
static short s_ringXY[2 * (2 * RING_MAX + 1) * (2 * RING_MAX + 1)];
static int   s_ringEnd[RING_MAX + 1];
static bool  s_ringReady = false;

static void BuildRingTable()
{
    int n = 0;
    for (int r = 0; r <= RING_MAX; ++r) {
        struct P { int x, y; double a; };
        static P cells[(2 * RING_MAX + 1) * (2 * RING_MAX + 1)];
        int c = 0;
        for (int y = -RING_MAX; y <= RING_MAX; ++y)
            for (int x = -RING_MAX; x <= RING_MAX; ++x)
                if ((int)(sqrt((double)(x * x + y * y)) + 0.5) == r) {
                    cells[c].x = x;  cells[c].y = y;
                    cells[c].a = atan2((double)y, (double)x);
                    ++c;
                }
        for (int i = 1; i < c; ++i)                    // by angle
            for (int j = i; j > 0 && cells[j].a < cells[j - 1].a; --j) std::swap(cells[j], cells[j - 1]);
        for (int i = 0; i < c; ++i) { s_ringXY[n++] = (short)cells[i].x; s_ringXY[n++] = (short)cells[i].y; }
        s_ringEnd[r] = n;
    }
    s_ringReady = true;
}

const short* RingTable() { if (!s_ringReady) BuildRingTable(); return s_ringXY; }
int RingEnd(int r)       { if (!s_ringReady) BuildRingTable(); return s_ringEnd[r < 0 ? 0 : r > RING_MAX ? RING_MAX : r]; }

// ===========================================================================
// kind 0x23, the NAB's blast. +0x26C4 collects the path points of
//  the frame (speed 100); while above 1 it gives one up and the index +0x26C8
//  steps one SHORT on through the ring table (the x, y read at idx / idx + 1,
//  so every other point takes y, x of neighbours - as in the original) until
//  the end of ring 7. Every point (offset * 32 + position + 16)
//    idx % 17 == 1: sound 0x43 (1 in 4) or 0x13
//    - e_unit2 0..0x1C, delay 3, added, type 6, +-16 px
//    - SplashDamage(point, 0x172 - idx, owner, 0x23): units in 32 px (own
//      ones too), buildings half, never the HQ
// ===========================================================================
bool CProjectile::NabBlastStep(int steps)
{
    if (!s_ringReady) BuildRingTable();
    m_ringAcc += steps;
    while (m_ringAcc > 1) {
        --m_ringAcc;
        ++m_ringIdx;
        if (m_ringIdx + 1 >= s_ringEnd[7]) return false;
        const int bx = s_ringXY[m_ringIdx] * 32 + m_x + 16;
        const int by = s_ringXY[m_ringIdx + 1] * 32 + m_y + 16;
        if (m_ringIdx % 17 == 1)
            g_Sound.PlayExplosion(RandN(4) == 1 ? SFX_STIHAC_BOOM : SFX_WALKER_NUKE, bx, by, true);
        CEffect* e = new CEffect;
        const int ey = RandN(32) + by - 16;
        e->Init(RandN(32) + bx - 16, ey, 3, g_spr_e_unit2, 0, 0x1D, 1, true);
        e->m_type = 6;
        e->m_blast = BLAST_MEDIUM;
        AddEffect(e);
        SplashDamage(bx, by, 0x172 - m_ringIdx, m_player, m_kind);
    }
    return true;
}

// ---------------------------------------------------------------------------
//  The building on a cell (the original reads the occupancy grid).
// ---------------------------------------------------------------------------
static CBuilding* BuildingAt(int cx, int cy)
{
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i) {
            CBuilding* b = g_buildings[p][i];
            if (b && !b->m_destroyed && b->m_hp > 0 && b->Covers(cx, cy))
                return b;
        }
    return NULL;
}

// ===========================================================================
// SplashDamage(x, y, value, player, kind)
//  1. every ground unit (not +0x4B airborne) of every player – friendly ones
//     too – whose centre is closer than 32 px: the sentry turrets
//     pass the damage to their sentry building (+0x68), the others lose +0x34
//     (and get the hit marker +0x5C = 180, +0x60 = 5).
//  2. the building on the cell under (x, y): by kind - 17 (bytes)
//     17, 18 and 26 spare the HQ (type 100), 24, 25 and 35 spare it and do half.
//  Building damage also goes to its counter +0x7C + player * 4
// ), which picks the new owner.
// ===========================================================================
void SplashDamage(int x, int y, int value, int player, int kind)
{
    auto hit = [player](CBuilding* b, int v) {
        b->m_hp -= v;
        if (player >= 0 && player < 3) b->m_damageBy[player] += v;
    };
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < g_unitCount[p]; ++i) {
            CMobileUnit* u = g_units[p][i];
            if (!u || u->m_dead || u->m_airborne) continue;
            int dx = x - u->m_x, dy = y - u->m_y;
            if (dx * dx + dy * dy >= 32 * 32) continue;
            if (u->m_type >= 0x6D && u->m_type <= 0x71) {
                if (CBuilding* b = TurretParent(u)) hit(b, value);
            } else
                { u->m_hp -= value; u->m_hitTimer = 0xB4; }
        }

    int cx = x >> 5, cy = y >> 5;
    if (cx <= 0 || cx >= g_mapW || cy <= 0 || cy >= g_mapH) return;
    CBuilding* b = BuildingAt(cx, cy);
    if (!b) return;
    switch (kind) {
    case 17: case 18: case 26:
        if (b->m_type == 100) return;
        break;
    case 24: case 25: case 35:
        if (b->m_type == 100) return;
        hit(b, value / 2);
        return;
    }
    hit(b, value);
}

// ===========================================================================
// impact, for the reconstructed kinds
//    sound (positional; here plain): 1 -> 20 (antiair strelba)
//      6 / 7 -> 22 (canon strelba); 2 and 11 have none
//    blast: 1, 6 -> blast_small, 2, 7 -> blast_verysmall
//      11 -> blast2_defrag
//    damage: kind 1 (and 10, 31) hits its target object only
//      an aircraft (+0x2C) or a unit (+0x34) – never a building; the others
//      do SplashDamage when the value is > 0.
//  27 / 28 / 29, 30 add specialfall_light / _medium / _heavy.
//  Not reconstructed: the craters / burnt ground (grid)
//  the other kinds' effects and debris.
// ===========================================================================
void CProjectile::Impact()
{
    switch (m_kind) {                                  // jump bytes
    case 1:           g_Sound.PlayExplosion(SFX_ANTIAIR_STRELBA, m_x, m_y); break;   // all on
    case 3: case 4:   g_Sound.PlayExplosion(SFX_ARTILERY_STRELBA, m_x, m_y); break;
    case 6: case 7:   g_Sound.PlayExplosion(SFX_CANON_STRELBA, m_x, m_y); break;
    case 15: case 16: g_Sound.PlayExplosion(SFX_EXPL_UNIT_TURET, m_x, m_y); break;          // (0x1C) the gun lands
    case 0x11:       g_Sound.PlayExplosion(SFX_EXPL_SENTRY, m_x, m_y); break;              // (0x1A)
    case 0x12:        if (RandN(2) == 0) g_Sound.PlayExplosion(SFX_HERCULES_BOOM, m_x, m_y); break;   // (0x41)
    case 0x18: case 0x19: g_Sound.PlayExplosion(SFX_METEOR, m_x, m_y, true); break;   // +-30 % pitch               // (0x46)
    case 0x1A:        g_Sound.PlayExplosion(SFX_STIHAC_BOOM, m_x, m_y); break;              // (0x43)
    }
    int blast = -1;
    switch (m_kind) {
    case 1: case 6:          blast = 1; break;
    case 2: case 7:          blast = 0; break;
    case 3:                  blast = 5; break;
    case 4:                  blast = 6; break;
    case 11:                 blast = 4; break;
    case 15: case 16: case 24: case 25: blast = 2; break;
    }
    if (blast >= 0) {
        CEffect* e = new CEffect;
        e->InitBlast(m_x, m_y, blast);
        if (m_kind == 0x18 || m_kind == 0x19) e->m_blast = BLAST_BIG;   // meteors
        AddEffect(e);
    }
    SowFrame* fall = NULL; int fallN = 0, fallX = m_x;
    switch (m_kind) {
    case 27:          fall = g_spr_specialfall_light;  fallN = 0x18; fallX += 2; break;
    case 28:          fall = g_spr_specialfall_medium; fallN = 0x10; fallX += 2; break;
    case 29: case 30: fall = g_spr_specialfall_heavy;  fallN = 0x13; break;
    }
    if (fall) {
        CEffect* e = new CEffect;
        e->Init(fallX, m_y, 2, fall, 0, fallN, 1, true);
        e->m_type = 6;
        AddEffect(e);
    }
    if (m_kind == 0x1A) {                              // fighter_ex 0..0x2C
        CEffect* e = new CEffect;
        e->Init(m_x, m_y, 4, g_spr_fighter_ex, 0, 0x2D, 1, true);
        e->m_type = 6;
        e->m_blast = BLAST_BIG;
        AddEffect(e);
    }
    if (m_kind == 0x12) {                              // bomba_ex 0..0x0C
        CEffect* e = new CEffect;
        e->Init(m_x, m_y, 4, g_spr_bomba_ex, 0, 0x0D, 1, true);
        e->m_type = 6;
        e->m_blast = BLAST_BIG;
        AddEffect(e);
        // two craters on free ground: not reconstructed
    }
    if (m_kind == 0x11) {                              // tripler shot, a ring of 34 blasts
        // offsets (filled): an ellipse of 64 x 41 px
        static const short kRing[34][2] = {
            { 64,  1}, { 64,  9}, { 59, 18}, { 52, 25}, { 42, 32}, { 32, 36}, { 27, 38}, { 17, 40},
            {  8, 41}, {  1, 40}, { 64, -9}, { 59,-18}, { 52,-25}, { 42,-32}, { 32,-36}, { 27,-38},
            { 17,-40}, {  8,-41}, {-64, -1}, {-64, -9}, {-59,-18}, {-52,-25}, {-42,-32}, {-32,-36},
            {-27,-38}, {-17,-40}, { -8,-41}, { -1,-40}, {-64,  9}, {-59, 18}, {-52, 25}, {-42, 32},
            {-32, 36}, {-27, 38} };
        for (int i = 0; i < 34; ++i) {
            const int px = m_x + kRing[i][0], py = m_y + kRing[i][1];
            const int bx = px + RandN(10) - 5, by = py + RandN(10) - 5;
            CEffect* e = new CEffect;
            e->InitBlast(bx, by, 1);                   // blast_small
            AddEffect(e);
            SplashDamage(px, py, 100, m_player, m_kind);   // (kind 17 spares the HQ)
            // two craters per point on free ground: not reconstructed
        }
        return;
    }

    if (m_kind == 0x13) {                              // repair
        // the building whose id is the target: hp += 2 * [owner]
        // +0x7C[owner] -= the same (not below 0), bodky_b 6..9 at every spark;
        // full -> hp = max and every advancer on it stops, event 0x17 (sentry
        // 25..29) / 0x18 for the advancer's owner
        if (m_targetKind == 2)
            if (CBuilding* b = GetBuilding(m_targetPlayer, m_targetSlot)) {
                const int v = 2 * (m_player == 0 ? g_70D728 : m_player == 1 ? g_70D72C : 0);
                b->m_hp += v;
                if ((unsigned)m_player < 3) {
                    b->m_damageBy[m_player] -= v;
                    if (b->m_damageBy[m_player] < 0) b->m_damageBy[m_player] = 0;
                }
                for (int i = 0; i < m_sparkN; ++i) {
                    CEffect* e = new CEffect;
                    e->Init(m_x + m_sparkX[i], m_y + m_sparkY[i], 4, g_spr_bodky_b, 6, 9, 1, true);
                    e->m_type = 6;
                    AddEffect(e);
                }
                if (b->m_hp >= b->m_maxHp) {
                    b->m_hp = b->m_maxHp;
                    ClearEngineersOn(b, (b->m_type >= 0x19 && b->m_type <= 0x1D) ? 0x17 : 0x18);
                }
            }
        return;
    }
    if (m_kind == 0x14) {                              // upgrade
        // on the target; when it reports the work done, every
        // advancer on the building stops
        if (m_targetKind == 2)
            if (CBuilding* b = GetBuilding(m_targetPlayer, m_targetSlot))
                // NOT original: the advancers stay on it while a line is left to upgrade
                if (b->EngineerUpgrade() && b->m_144 >= b->m_productionCount) ClearEngineersOn(b, 0);
        return;
    }
    if (m_kind == 0x15) {
        // The building whose map id (+0x90) is the target (+0x2688), in every
        // list: hp -= 2 * [owner], +0x7C[owner] += the same, +0x118 = 1
        // (arms), and bodky_r 6..0x10 (delay 2, type 6).
        if (m_targetKind == 2 && (unsigned)m_player < 2)
            if (CBuilding* b = GetBuilding(m_targetPlayer, m_targetSlot)) {
                const int v = 2 * (m_player == 0 ? g_70D728 : g_70D72C);
                b->m_hp -= v;
                b->m_damageBy[m_player] += v;
                b->m_118 = 1;
                CEffect* e = new CEffect;
                if (g_advancerSparks > 0) {
                    static unsigned s_seed;            // not the game's random numbers: picture only
                    e->Init(m_x, m_y, 1, g_spr_bodky_r, 0, 1, max(1, (int)(60 * g_advancerSparkTime)), true);
                    e->m_sparks = g_advancerSparks;
                    e->m_seed = ++s_seed;
                } else
                    e->Init(m_x, m_y, 2, g_spr_bodky_r, 6, 0x10, 1, true);
                e->m_type = 6;
                AddEffect(e);
            }
        return;
    }
    if (m_kind == 1 || m_kind == 10 || m_kind == 31) { // direct hit
        if (m_targetKind == 4) {                       // an aircraft (id kind 4), hp +0x2C
            DamageAircraft(m_targetPlayer, m_targetSlot, m_value);
            return;
        }
        if (m_targetKind == 1 && (unsigned)m_targetPlayer < 3 &&
            (unsigned)m_targetSlot < MAX_UNITS) {
            if (CMobileUnit* u = g_units[m_targetPlayer][m_targetSlot])
                if (!u->m_dead) { u->m_hp -= m_value; u->m_hitTimer = 0xB4; }
        }
        return;
    }
    if (m_value > 0)
        SplashDamage(m_x, m_y, m_value, m_player, m_kind);
}

// ===========================================================================
// shadow pass: kind 2 = gula2[1] on the ground (y + height)
// ===========================================================================
void CProjectile::DrawShadow(WORD* bits, int pitch)
{
    if (m_kind == 2 || m_kind == 3)
        DrawSpriteShadow(m_x, m_y + m_height, g_spr_gula2[1], bits, pitch, true);
    else if ((m_kind == 15 || m_kind == 16) && (unsigned)m_set < BOOM_KINDS && m_frame < 80)
        DrawSpriteShadow(m_x, m_y + m_height, (m_kind == 15 ? g_boomBlue : g_boomGreen)[m_set][m_frame], bits, pitch, true);
    else if (m_kind == 13)                             // the wreck piece on the ground
        DrawSpriteShadow(m_x, m_y + m_height, (m_sparkN ? g_spr_wreck_bu2 : g_spr_wreck_bu1)[m_frame % 20], bits, pitch, true);
    else if (m_kind == 4)
        DrawSpriteShadow(m_x, m_y + m_height, g_spr_gula2[2], bits, pitch, true);
    // air strike payloads: on the ground line +0xC0 (jump bytes)
    else if (m_kind == 0x12)
        DrawSpriteShadow(m_x, m_height, (m_sparkN ? g_spr_bomba_r : g_spr_bomba_l)[m_frame % 20], bits, pitch, true);
    else if (m_kind == 0x18)
        DrawSpriteShadow(m_x, m_height, g_spr_meteor_medium[m_frame % 40], bits, pitch, true);
    else if (m_kind == 0x19)
        DrawSpriteShadow(m_x, m_height, g_spr_meteor_small[m_frame % 40], bits, pitch, true);
    else if (m_kind == 0x1A)
        DrawSpriteShadow(m_x, m_height, g_spr_fighter_bomb[m_frame % 20], bits, pitch, true);
}

// ===========================================================================
// sprite pass (jumps)
//    1: missile[dir] + MissileFlare[0] added
//    2: gula2[1]            11: plasma[frame] added       6, 7: nothing
// draws the same sprites again through (a deferred
//  screen-space list); that layer isn't reconstructed.
// ===========================================================================
void CProjectile::Draw(WORD* bits, int pitch)
{
    Gfx::GlowScope glow;
    switch (m_kind) {
    case 1:
        DrawSprite(m_x, m_y, false, g_spr_missile[m_dir & 31], bits, pitch);
        DrawSpriteAdd(m_x, m_y, false, g_spr_missileflare[0], bits, pitch);
        break;
    case 2:
        DrawSprite(m_x, m_y, false, g_spr_gula2[1], bits, pitch);
        break;
    case 11:
        DrawSpriteAdd(m_x, m_y, false, g_spr_plasma[m_frame % 5], bits, pitch);
        break;
    case 0x20:                                         // main-menu light, 001_lights[0] added
        DrawSpriteAdd(m_x, m_y, false, g_menuLights[0], bits, pitch);
        break;
    case 3:
        DrawSprite(m_x, m_y, false, g_spr_gula2[1], bits, pitch);
        break;
    case 15: case 16:                                  // _blueboom / _grenboom
        if ((unsigned)m_set < BOOM_KINDS && m_frame < 80)  // [gun kind +0x2680][frame], DrawSprite
            DrawSprite(m_x, m_y, false, (m_kind == 15 ? g_boomBlue : g_boomGreen)[m_set][m_frame], bits, pitch);
        break;
    case 0x16:                                         // fighter_smoke, subtractive
        if (m_frame < 200)
            DrawSpriteSubtract(m_x, m_y, g_spr_fighter_smoke[m_frame], bits, pitch, false);
        break;
    case 13:                                           // set + variant * 20
        DrawSprite(m_x, m_y, false, (m_sparkN ? g_spr_wreck_bu2 : g_spr_wreck_bu1)[m_frame % 20], bits, pitch);
        break;
    case 4:
        DrawSprite(m_x, m_y, false, g_spr_gula2[2], bits, pitch);
        break;
    case 28:                                           // set (= elektron + 1)
        DrawSpriteAdd(m_x, m_y, false, g_spr_elektron[(m_frame + 1) % 30], bits, pitch);
        break;
    case 29: case 30:
    case 0x21:                                         // the load/save screen lights (27_SaveLoad.cpp)
        DrawSpriteAdd(m_x, m_y, false, g_spr_heavylaser[0], bits, pitch);
        break;
    case 34:
        DrawSpriteAdd(m_x, m_y, false, g_spr_walker_blast[0], bits, pitch);
        break;
    case 0x11:                                         // tripler_ph, added
        DrawSpriteAdd(m_x, m_y, false, g_spr_tripler_ph[m_frame % 21], bits, pitch);
        break;
    case 0x12:                                         // bomba_l / bomba_r (+0x268C)
        DrawSprite(m_x, m_y, false, (m_sparkN ? g_spr_bomba_r : g_spr_bomba_l)[m_frame % 20], bits, pitch);
        break;
    case 0x18:                                         // aura
        DrawSprite(m_x, m_y, false, g_spr_meteor_medium[m_frame % 40], bits, pitch);
        DrawSpriteHalfAdd(m_x, m_y, g_spr_meteor_medium_aura[m_frame % 40], bits, pitch);
        break;
    case 0x19:
        DrawSprite(m_x, m_y, false, g_spr_meteor_small[m_frame % 40], bits, pitch);
        DrawSpriteHalfAdd(m_x, m_y, g_spr_meteor_small_aura[m_frame % 40], bits, pitch);
        break;
    case 0x1A:                                         // fighter_bomb
        DrawSprite(m_x, m_y, false, g_spr_fighter_bomb[m_frame % 20], bits, pitch);
        break;
    case 0x13: case 0x15:
        for (int i = 0; i < m_sparkN; ++i)
            DrawSpriteAdd(m_x + m_sparkX[i], m_y + m_sparkY[i], false,
                          (m_kind == 0x13 ? g_spr_bodky_b : g_spr_bodky_r)[m_sparkF[i]], bits, pitch);
        break;
    }
}

// ===========================================================================
// effect Init: the frame list is set[first..end) repeated
// ===========================================================================
void CEffect::Init(int x, int y, int delay, SowFrame* set, int first, int end, int repeat, bool additive)
{
    m_x = x;  m_y = y;
    m_timer = m_delay = delay;
    m_additive = additive;
    m_type = 0;  m_frame = 0;
    m_frames.clear();
    for (int r = 0; r < repeat; ++r)
        for (int f = first; f < end; ++f)
            m_frames.push_back(set[f]);
}

// ===========================================================================
// blast(x, y, size): set + size * 0xA0 (blast_verysmall
//  _small, _medium, _big, blast2_defrag, _artligh, _artheav), 22 frames
//  (23 for size 4, 30 for 5 and 6), 4 ticks each, added; type 6
// ===========================================================================
void CEffect::InitBlast(int x, int y, int size)
{
    static SowFrame* const kSets[7] = {
        g_spr_blast_verysmall, g_spr_blast_small, g_spr_blast_medium, g_spr_blast_big,
        g_spr_blast2_defrag, g_spr_blast2_artligh, g_spr_blast2_artheav };
    int n = (size == 4) ? 0x17 : (size == 5 || size == 6) ? 0x1E : 0x16;
    static const Blast kBlasts[7] = { BLAST_SMALL, BLAST_SMALL, BLAST_MEDIUM, BLAST_BIG, BLAST_SMALL, BLAST_MEDIUM, BLAST_MEDIUM };
    Init(x, y, 4, kSets[size < 0 || size > 6 ? 0 : size], 0, n, 1, true);
    m_type = 6;
    m_blast = kBlasts[size < 0 || size > 6 ? 0 : size];
}

// ===========================================================================
// one frame every m_delay ticks; false after the last one.
//  (Type 10 rises 1 px every +0x18 ticks, +0x4C moves toward +0x44/+0x48:
//  not used by these effects.)
// ===========================================================================
bool CEffect::Update()
{
    for (int t = 0; t < g_ticks; ++t) {
        if (--m_timer <= 0) {
            m_timer = m_delay;
            ++m_frame;
        }
        if (m_frame >= (int)m_frames.size()) return false;
    }
    return true;
}

// ===========================================================================
// draw the current frame (through; drawn directly here
//  added when +0x1C is set)
// ===========================================================================
// Dots flying away from the centre, slowing down, falling a little and fading
static void DrawSparks(const CEffect& e)
{
    const float t = (float)e.m_frame / e.m_frames.size(), out = 1.f - (1.f - t) * (1.f - t);
    unsigned n = e.m_seed * 2654435761u;
    auto random = [&] { n = n * 1664525u + 1013904223u; return (n >> 16) / 65535.f; };
    for (int i = 0; i < e.m_sparks; ++i) {
        const float angle = (i + random()) * 6.2831853f / e.m_sparks, dist = (14.f + 30.f * random()) * out;
        const float x = e.m_x + cosf(angle) * dist, y = e.m_y + sinf(angle) * dist * 0.8f + 14.f * t * t;
        const float size = (1.1f + 0.5f * random()) * (1.f - 0.6f * t);
        Gfx::DrawSpriteScaled(e.m_frames[e.m_frame], x - g_scrollX, y - g_scrollY, size,
                              Gfx::Color{ 1, 1, 1, 1.f - t * t }, Gfx::BLEND_ADD);
    }
}

void CEffect::Draw(WORD* bits, int pitch)
{
    if (m_frame < 0 || m_frame >= (int)m_frames.size() || !m_frames[m_frame]) return;
    Gfx::GlowScope glow(m_glow && m_type != 0x0E && m_type != 9);   // smoke doesn't
    if (m_type == 0x0E && !bits) {                     // missile / shell trail: dark smoke
        Gfx::MaskTest(0, 0);
        Gfx::DrawSmoke(m_frames[m_frame], (float)(m_x - g_scrollX), (float)(m_y - g_scrollY), 1.f, kTrailColor);
        return;
    }
    if (m_sparks > 0) { DrawSparks(*this); return; }
    SowFrame frame = m_frames[m_frame];
    if (m_frame + 1 < (int)m_frames.size())            // in-between frames of mods
        frame = FrameBefore(frame, m_frames[m_frame + 1], m_delay - m_timer, m_delay);
    if (m_additive) DrawSpriteAdd(m_x, m_y, false, frame, bits, pitch);
    else            DrawSprite(m_x, m_y, false, frame, bits, pitch);
}

// ===========================================================================
// register (id 0 path): first empty slot of the owner's list
// ===========================================================================
bool AddProjectile(CProjectile* p, int targetKind, int targetPlayer, int targetSlot)
{
    int pl = p->m_player;
    if ((unsigned)pl >= 3) { delete p; return false; }
    int slot = 0;
    while (slot < g_projectileCount[pl] && g_projectiles[pl][slot]) ++slot;
    if (slot >= MAX_PROJECTILES) { delete p; return false; }
    p->m_targetKind = targetKind;                      // +0x2688
    p->m_targetPlayer = targetPlayer;
    p->m_targetSlot = targetSlot;
    p->BuildPath();
    g_projectiles[pl][slot] = p;
    if (slot >= g_projectileCount[pl]) g_projectileCount[pl] = slot + 1;
    return true;
}

void AddEffect(CEffect* e) { g_effects.push_back(e); }

// (single player): every explosion of a destruction
// sequence throws three kind 0x0E and three kind 0x0D pieces, value 0x50,
// target (0, 0), owner = the building's player (picks the path)
void SpawnDebris(int x, int y, int player)
{
    for (int kind = 14; kind >= 13; --kind)
        for (int i = 0; i < 3; ++i) {
            CProjectile* p = new CProjectile;
            p->Init(kind, 0x50, x, y, 0, 0, player);
            AddProjectile(p, 0, -1, -1);
        }
}

// ===========================================================================
// per player every projectile's Update; false
//  (Impact, delete, trim the count). Effects: each
//  removed when it returns false.
// ===========================================================================
void UpdateProjectiles(int p)
{
    if ((unsigned)p >= 3) return;
    for (int i = 0; i < g_projectileCount[p] && i < MAX_PROJECTILES; ++i) {
        CProjectile* pr = g_projectiles[p][i];
        if (pr && !pr->Update()) {
            pr->Impact();
            delete pr;
            g_projectiles[p][i] = NULL;
        }
    }
    while (g_projectileCount[p] > 0 && !g_projectiles[p][g_projectileCount[p] - 1])
        --g_projectileCount[p];
}

void Projectiles_ForgetUnit(int player, int slot)
{
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < g_projectileCount[p] && i < MAX_PROJECTILES; ++i) {
            CProjectile* pr = g_projectiles[p][i];
            if (pr && pr->m_targetKind == 1 && pr->m_targetPlayer == player && pr->m_targetSlot == slot)
                pr->m_targetKind = 0;
        }
}

// Update every effect; false deletes it (vtable +4) and closes the gap
void UpdateEffects()
{
    for (size_t i = 0; i < g_effects.size();) {
        if (!g_effects[i]->Update()) {
            delete g_effects[i];
            g_effects.erase(g_effects.begin() + i);
        } else
            ++i;
    }
}

// ===========================================================================
// projectile shadows, sprites, then
//  the effects
// ===========================================================================
void DrawProjectiles()
{
    ScreenLock sc;
    if (!sc.ok) return;
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < g_projectileCount[p]; ++i)
            if (CProjectile* pr = g_projectiles[p][i]) pr->DrawShadow(sc.bits, sc.pitch);
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < g_projectileCount[p]; ++i)
            if (CProjectile* pr = g_projectiles[p][i]) pr->Draw(sc.bits, sc.pitch);
    for (CEffect* e : g_effects)
        e->Draw(sc.bits, sc.pitch);
}

// ===========================================================================
// satellite laser (kind 10, fired by ShootInfiltrators
//  at an advancer over a protected building): at the end point of the path
//  (x = path[len-2], y = path[len-1] - 0x17), shown only while that y is in
//  [scrollY, scrollY + 0x1E0]: satlaser[4 + frame] added there, then a column
//  of 13 satlaser[frame] going up, 0x2E px apart (all, no depth).
//  frame = +0x2670 (0..3, 4 ticks each, Init).
// ===========================================================================
void CProjectile::DrawSatLaser(WORD* bits, int pitch)
{
    Gfx::GlowScope glow;
    if (m_kind != 10 || m_pathLen < 2) return;
    const int x = m_path[m_pathLen - 2];               // +0xD3C + len * 4
    int y = m_path[m_pathLen - 1] - 0x17;              // +0xD40 + len * 4
    if (y > g_scrollY + 0x1E0 || y < g_scrollY) return;
    const int f = m_frame & 3;
    DrawSpriteAdd(x, y, false, g_spr_satlaser[4 + f], bits, pitch);
    y -= 0x2E;
    for (int i = 0; i < 13; ++i, y -= 0x2E)
        DrawSpriteAdd(x, y, false, g_spr_satlaser[f], bits, pitch);
}

// after the aircraft pass, before the clouds - for every
// projectile of every owner (the back buffer stays locked from the passes before)
void DrawSatLasers()
{
    ScreenLock sc;
    if (!sc.ok) return;
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < g_projectileCount[p] && i < MAX_PROJECTILES; ++i)
            if (CProjectile* pr = g_projectiles[p][i]) pr->DrawSatLaser(sc.bits, sc.pitch);
}

// ===========================================================================
// the smoke emitter over a dead unit: +0x04/+0x08
//  position, +0x10 0 (puffs on), +0x14 puffs left (20), +0x18 timer (5 first,
//  then 20). Each tick of the frame: --timer; at 0 a puff (projectile kind
//  0x16, owner 0) from (x, y) toward (x + 80 + rand(80), y - 80 - rand(40)).
//  Removed (false) once no puffs are left.
// ===========================================================================
struct WreckSmoke { int x, y, puffs, timer; };
static std::vector<WreckSmoke> s_wreckSmoke;

void SpawnWreckSmoke(int x, int y)
{
    WreckSmoke s = { x, y, 20, 5 };
    s_wreckSmoke.push_back(s);
}

void SmokingWrecks(std::vector<POINT>& out)
{
    for (const WreckSmoke& s : s_wreckSmoke) out.push_back(POINT{ s.x, s.y });
}

void UpdateWreckSmoke()
{
    for (size_t i = 0; i < s_wreckSmoke.size();) {
        WreckSmoke& s = s_wreckSmoke[i];
        bool alive = true;
        for (int t = 0; t < g_ticks; ++t) {
            if (s.puffs <= 0) { alive = false; break; }
            if (--s.timer > 0) continue;
            s.timer = 20;
            --s.puffs;
            CProjectile* p = new CProjectile;
            const int tx = RandN(80) + s.x + 80;
            const int ty = s.y - RandN(40) - 80;
            p->Init(0x16, 0, s.x, s.y, tx, ty, 0);
            AddProjectile(p, 0, -1, -1);               // (owner 0's list)
        }
        if (alive) ++i;
        else s_wreckSmoke.erase(s_wreckSmoke.begin() + i);
    }
}

void FreeProjectiles()
{
    s_wreckSmoke.clear();
    for (int p = 0; p < 3; ++p) {
        for (int i = 0; i < MAX_PROJECTILES; ++i) {
            delete g_projectiles[p][i];
            g_projectiles[p][i] = NULL;
        }
        g_projectileCount[p] = 0;
    }
    for (CEffect* e : g_effects) delete e;
    g_effects.clear();
}
