// Building.h – buildings and sentries: the 0x3A0-byte object built by CreateUnit
// and set up by Init. Mobile units are a different class.
//
// Types: 25..29 sentries (sentry01..03), 100 HQ, 101 light, 102 medium, 103 heavy
// factory, 104 air factory, 105 mine, 106 research lab, 107 wind power, 108 walker factory.
//
// Per player list of MAX_BUILDINGS (300 in the original), count. Sentries count too.
//
// States (+0x48) and their frame ranges [range[s], range[s + 1]):
//   0..2  under construction, by hp: < 1/3, < 2/3, rest       (+0x68 set)
//   3     working          4  damaged (hp <= max/2)
//   5     destroyed (+0x69 or hp <= 0)                           6  neutral owner (player 2)
// A range of more than one frame is animated: +0x4C steps every +0x58 frames.
#pragma once
#include "SowCommon.h"
#include "Sprites.h"

enum { MAX_PLAYERS = 3, MAX_BUILDINGS = 2000 };

enum { ADVANCER_SPAWN_TICKS = 30 };                    // NOT original: advancer (re)spawn delay, 0.5 s

class CBuilding                                        // 0x3A0 bytes in the original
{
public:
    CBuilding();

    // Init(cx, cy, player, type, ...): layout, hit points, map object
    bool Init(int cx, int cy, int player, int type);
    // finish construction at once (pending hit points -> hp)
    void CompleteConstruction();
    // install the five product entries and their five paired
    // mission parameters (EDT r2..r11) on production buildings.
    void SetupProduction(const int* values);
    // the panel's product button for line `slot`
    // (< +0x144): pays the record's research (+0x1C) and turns the
    // product into its next level while the upgrades (+0x20) are below +0x24.
    bool UpgradeProduction(int slot);
    // one advancer upgrade hit (kind 0x14): +0x148 + [owner]
    // at the line's target (+0x168 + line * 0x28) the next line runs (+0x144 + 1),
    // event 4. true when every line runs (or one was just added).
    bool EngineerUpgrade();
    // per frame: blink, construction, animation, state. false = remove.
    bool Update();
    // the target blink: +0x14C on, +0x150 timer 5, +0x154 phase 1
    // +0x158 8 toggles; the sentry's gun object (+0x68 == +0x90) blinks too
    void StartBlink();
    // with +0x114 (.edt r14) set: once +0x118 was raised by a kind
    // 0x15 hit and the +0x11C cooldown is over, every enemy type 40 (airborne 1I)
    // over the footprint gets a kind 10 / 1000 shot; cooldown 240 ticks
    void ShootInfiltrators();
    bool m_hitBlinkOn;  int m_hitBlinkTimer, m_hitBlinkPhase, m_hitBlinkCount;
    // one-shot destruction: effect/event, footprint cleanup, turret detach.
    void Destroy();
    // start sequence s (2 = destruction): clears the selection, +0x10C = +0x108, +0x110 = 1
    void SetSequence(int s);
    // one step of the sequence; false when the destruction sequence is over
    bool SequenceStep();
    // footprint cell test through the mask (+0x98), what stamps into the grids
    bool Covers(int x, int y) const;
    // map object: shadow, sprite, depth mask
    void Draw(WORD* bits, int pitch);

    int  FrameIndex() const;                           // shown now, -1 = nothing
    SowFrame Frame() const;                            // NULL = nothing
    int  FrameStart() const { return (m_state >= 0 && m_state <= 7) ? m_range[m_state] : 0; }
    bool IsAnimated() const;

    int   m_cx, m_cy;                                  // +0x04 / +0x08  top-left cell
    int   m_cx1, m_cy1;                                // +0x0C / +0x10  cx + w, cy + h
    int   m_w, m_h;                                    // +0x14 / +0x18  footprint in cells
    int   m_offX, m_offY;                              // +0x1C / +0x20  sprite hotspot inside the footprint
    int   m_kind;                                      // +0x24  index into kBuildNames / g_build* tables
    int   m_range[8];                                  // +0x28 .. +0x44  first frame of each state
    int   m_state;                                     // +0x48  -1 until the first Update
    int   m_anim;                                      // +0x4C  frame inside the state's range
    int   m_lastAnim;                                  // +0x50
    int   m_animTimer;                                 // +0x54
    int   m_animDelay;                                 // +0x58  6000 = never
    bool  m_animShadow;                                // +0x5C  shadow redrawn with the animation
    int   m_blink;                                     // +0x60  0..15, steps every 3 ticks
    int   m_blinkTimer;                                // +0x64
    bool  m_building;                                  // +0x68  under construction
    bool  m_destroyed;                                 // +0x69
    bool  m_selected[MAX_PLAYERS];                     // +0x88  selection flags by player
    int   m_pendingHp;                                 // +0x6C  moves into hp, 150 per frame
    int   m_maxHp;                                     // +0x70
    int   m_hp;                                        // +0x74
    int   m_78;                                        // +0x78  (0x48 sentries, 0x90 buildings)
    int   m_player;                                    // +0x8C
    int   m_type;                                      // +0x94
    int   m_advancer;                                  // +0xFC  HQ: id of its advancer (type 0x28), 0 none
    int   m_114;                                       // +0x114 (.edt r14)
    int   m_118;                                       // +0x118 hit by a kind 0x15 projectile
    int   m_11C;                                       // +0x11C cooldown, ticks
    int   m_144;                                       // +0x144 (.edt r1)
    int   m_upgradeProgress;                           // +0x148 engineer upgrade progress toward the
                                                       // next line
    int   m_outputX[3];                                // +0x124 spawn A / +0x12C drive-out B / +0x134 fallback C
    int   m_outputY[3];                                // +0x128 / +0x130 / +0x138
    int   m_mask[25];                                  // +0x98  footprint mask, row = y, 1 = occupied
    int   m_damageBy[3];                               // +0x7C  damage dealt by each player
    int   m_seq;                                       // +0x104 0 none, 2 destruction sequence
    int   m_seqCount;                                  // +0x108 explosions + 1 (5; 2 for type 25)
    int   m_seqLeft;                                   // +0x10C
    int   m_seqTimer;                                  // +0x110
    bool  m_seqDone[2];                                // +0x100 / +0x101 sequence 1 / 2 finished
    int   m_productionBase[5];                         // record +0x08 the EDT product, kept for
    int   m_productionProduct[5];                      // original slots +0x160,+0x188,.. product id
    int   m_productionParam[5];                        // original slots +0x180,+0x1A8,.. paired EDT value
    int   m_productionCount;                           // original +0x140: number of nonzero products
    int   m_rallyX, m_rallyY;                          // +0x2C0 / +0x2C4 rally point (pixels), -1 none
    int   m_productionTarget[5];                       // original record +0x0C
    int   m_productionProgress[5];                      // original record +0x10
    int   m_productionRate[5];                          // original record +0x14 (starts at 30)
    int   m_productionResearch[5];                      // original record +0x1C
    int   m_productionUpgrades[5];                      // original record +0x20 upgrades done (max +0x24 = param)
    int   m_productionReady[5];                         // original record +0x18 finished; then ticks waiting for the exit
    int   m_productionClock[5];                         // tick phase for the 60-step production rate table
    int   m_advancerWait = ADVANCER_SPAWN_TICKS;        // NOT original: HQ, ticks until the next advancer
    unsigned m_serial = 0;                              // unique, slots are reused
    bool  m_netKill = false;                            // multiplayer client: the server says it fell
};

extern CBuilding* g_buildings[MAX_PLAYERS][MAX_BUILDINGS];
extern int        g_buildingCount[MAX_PLAYERS];

// CreateUnit(cx, cy, player, type, instant, 0): first free slot of the
// player's list (or a new one, at most MAX_BUILDINGS). instant (1 from the mission script)
// finishes the construction at once; a neutral building then has half its hit points.
CBuilding* CreateBuilding(int cx, int cy, int player, int type, bool instant);
CBuilding* CreateBuildingAt(int slot, int cx, int cy, int player, int type, bool instant);
void RemoveBuilding(int player, int slot);
void SpawnTeleportFlash(int cx, int cy);               // a unit appears in the walker factory
bool SetBuildingAnimDelay(int type, int ticks);        // ticks per frame, for new and loaded buildings
// building `index` of `player`, NULL if out of range or empty
CBuilding* GetBuilding(int player, int index);
// Renew(player, index, owner id): the destroyed building comes back under
// construction for the player that did the most damage (+0x7C), same type and products
CBuilding* RenewBuilding(int player, int index);
// NOT original as a function: deletes every building (part of ResetGame)
void FreeBuildings();
// State 7 render step for buildings (inside), back buffer locked here
void DrawBuildings();
// Original building overlay pass: selection marker and HP bar.
void DrawBuildingSelection(int player);
int  BuildingTypeMaxHp(int type);
// Footprint of a building type: w x h cells and mask (row = y, '1' = occupied); null if unknown
const char* BuildingFootprint(int type, int* w, int* h);
// Editor preview: working frame drawn at (cx * 32 + offX, cy * 32 + offY); null if unknown / not loaded
SowFrame BuildingPreviewSprite(int type, int player, int* offX, int* offY);
// Turret unit type on a sentry (0 = none) and its row offset in cells
int SentryTurretType(int type, int* dy);
// State 7 logic step for one player's buildings (inside)
void UpdateBuildings(int player);
// the x cell of the entrance: cx + w / 2
inline int BuildingEntranceX(const CBuilding* b) { return b->m_cx + (b->m_w >> 1); }
// the y cell of the entrance: cy + 1 for 0x1C / 0x1D / 0x6C, else the
// first footprint row of the middle column (cy + h / 2 when none)
int  BuildingEntranceY(const CBuilding* b);
// End of Serialize: every unit of type 0x28 becomes +0xFC of the first
// HQ (100) of its player that has none
void LinkAdvancers();
// every HQ whose advancer is gone gets a new one (type 0x28 at
// cx + 1, cy + 1) and event 9; players 0 and 1 unless the mission says otherwise
void RespawnAdvancers();
