// Projectile.h – projectiles (0x26CC-byte objects) and effect sprites (0x50-byte objects)
//
// Projectiles: registered per owner in g_projectiles ([3][500]) by AddProjectile,
// which also builds the flight path.
// Per frame moves along the path; at the end of it the object is removed
// and the removal runs the impact: sound, blast effect, damage.
// Draw passes: shadow, sprite, overlay (see .cpp).
//
// Effects: Init, blast Init, Update
// Draw; list g_effects.
//
// Reconstructed: the kinds the turrets and units fire (1..4, 6..11, 27..31, 34),
// the air strike payloads, the engineer sparks, debris, the gun pieces and the
// NAB's blast (0x23). Others fall back to Init's default (speed 1800, no sprite).
#pragma once
#include "SowCommon.h"
#include "Sprites.h"
#include <vector>

enum { MAX_PROJECTILES = 500, MAX_PATH_INTS = 0x4000 };   // NOT original (0x640): room for meteors from off-map

class CProjectile                                      // 0x26CC bytes in the original
{
public:
    // Init(kind, value, sx, sy, tx, ty, player)
    void Init(int kind, int value, int sx, int sy, int tx, int ty, int player);
    // builds the path and moves to its first point
    void BuildPath();
    // false when the end of the path is reached
    bool Update();
    // the impact (sound, blast, damage)
    void Impact();
    // kind 0x23: blasts spreading over the ring table; false when done
    bool NabBlastStep(int steps);
    void DrawShadow(WORD* bits, int pitch);
    void Draw(WORD* bits, int pitch);
    void DrawSatLaser(WORD* bits, int pitch);          // (kind 10 only)

    int   m_x, m_y;                                    // +0x04 / +0x08
    int   m_height;                                    // +0xC0   arc height at the current point
    int   m_arc[MAX_PATH_INTS / 2];                    // +0xC4   arc height per path point
    int   m_path[MAX_PATH_INTS];                       // +0xD44  x, y pairs
    int   m_pathIdx;                                   // +0x2644 index into m_path (ints)
    int   m_pathLen;                                   // +0x2648 ints in m_path
    int   m_trailTimer, m_trailDelay;                  // +0x264C / +0x2650
    int   m_dir;                                       // +0x2654 32 directions (kind 1)
    int   m_kind;                                      // +0x2658
    int   m_value;                                     // +0x2660 damage
    int   m_speed;                                     // +0x2664 path points per second
    int   m_player;                                    // +0x266C owner
    int   m_frame, m_frames;                           // +0x2670 / +0x2674 animation
    int   m_animTimer, m_animDelay;                    // +0x2678 / +0x267C
    int   m_targetKind, m_targetPlayer, m_targetSlot;  // +0x2688 target object id
    int   m_sx, m_sy, m_tx, m_ty;                      // +0x269C .. +0x26A8
    int   m_skip;                                      // +0x26AC path points skipped at start
    int   m_stepAcc;                                   // NOT original, see Update
    int   m_set;                                       // +0x2680 sprite set (kinds 0x0F/0x10: the gun kind)
    int   m_class;                                     // +0x265C (-1 at Init; the dead unit's weight class)
    int   m_ringAcc, m_ringIdx;                        // +0x26C4 / +0x26C8 kind 0x23 (the NAB's blast)
    // engineer kinds 0x13 / 0x14 / 0x15 (Init)
    // a cloud of sparks around the point, offsets +0x0C / +0x48, frame +0x84
    enum { MAX_SPARKS = 12 };
    int   m_sparkN;                                    // +0x268C
    int   m_sparkX[MAX_SPARKS], m_sparkY[MAX_SPARKS], m_sparkF[MAX_SPARKS];
};

enum Blast { BLAST_NONE, BLAST_SMALL, BLAST_MEDIUM, BLAST_BIG, BLAST_HUGE };   // same as ModBlastSize

class CEffect                                          // 0x50 bytes in the original
{
public:
    // Init(x, y, delay, frames, first, end, repeat, additive)
    void Init(int x, int y, int delay, SowFrame* set, int first, int end, int repeat, bool additive);
    // blast(x, y, size): extras\blast_* 0..6
    void InitBlast(int x, int y, int size);
    bool Update();
    void Draw(WORD* bits, int pitch);

    int   m_x, m_y;                                    // +0x08 / +0x04
    int   m_timer, m_delay;                            // +0x0C / +0x10
    bool  m_additive;                                  // +0x1C
    std::vector<SowFrame> m_frames;                    // +0x20 CPtrArray
    int   m_type;                                      // +0x34
    int   m_frame;                                     // +0x38
    Blast m_blast = BLAST_NONE;                        // for mods: it's an explosion
    bool  m_glow = true;                               // shines when additive
    int   m_sparks = 0;                                // > 0: that many dots flying away from the centre
    unsigned m_seed = 0;
};

extern CProjectile* g_projectiles[3][MAX_PROJECTILES];
extern int          g_projectileCount[3];
extern std::vector<CEffect*> g_effects;
extern int   g_advancerSparks;                         // for mods: sparks flying away from an advancer's hit, 0 = original picture
extern float g_advancerSparkTime;                      // seconds they live

// first free slot of the owner, then builds the flight path
bool AddProjectile(CProjectile* p, int targetKind, int targetPlayer, int targetSlot);
void AddEffect(CEffect* e);
// the six debris pieces of one building explosion (kinds 0x0E, 0x0D)
void SpawnDebris(int x, int y, int player);
// splash damage(x, y, value, player, kind)
void SplashDamage(int x, int y, int value, int player, int kind);
// the ring table (x, y shorts by growing distance) and the short
// index where ring r ends ([r]; ring 32 = the count)
const short* RingTable();
int RingEnd(int r);

// the smoke over a dead unit (0x1C-byte object, list)
// 20 puffs (kind 0x16), one every 20 ticks after the first 5
void SpawnWreckSmoke(int x, int y);
void SmokingWrecks(std::vector<POINT>& out);           // where they burn now
void UpdateWreckSmoke();                               // each, false -> removed
void UpdateProjectiles(int player);                    // one owner's list
// the unit in this slot is gone: its projectiles fly on but hit nothing
void Projectiles_ForgetUnit(int player, int slot);
void UpdateEffects();                                  // the effect list
void DrawProjectiles();                                // passes, back buffer locked here
void DrawSatLasers();                                  // for every projectile
void FreeProjectiles();
