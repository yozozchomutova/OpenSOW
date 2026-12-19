// Aircraft.h – air strikes / carry-alls (0xB4-byte objects) and the clouds (0x14-byte objects)
//
// STAGED (ClaudeOutput/staging/AirForces): not part of the build yet, see INTEGRATION.md.
// Reference decompilation: Decompiled/20_AirForces.cpp.
//
// Aircraft: CObject, registered per owner in g_aircraft ([3][30]) and removed per slot.
//   type 0x1E bomber    (bomber_l / bomber_r)      drops kind 0x12 bombs
//   type 0x1F carry-all (carryAll, _down, _rear)    lands units
//   type 0x20 fighter   (fighter)                   fires kind 0x1A missiles
//   type 0x21 tripler   (tripler)                   hovers, fires six kind 0x11 shots
//   type 0x22 meteors   (no sprite)                 20 x kind 0x18 / 0x19 meteors
// Per tick: crash step when hp <= 0, then the type step and the payload drop.
// Draw: shadow, sprite (sorted by y).
//
// Clouds: Spawn (left edge), Scatter (anywhere), Move, shadow, sprite;
// the count comes from the clouds setting.
#pragma once
#include "SowCommon.h"
#include "Sprites.h"
#include <vector>

enum {
    AIR_BOMBER = 0x1E, AIR_CARRYALL = 0x1F, AIR_FIGHTER = 0x20,
    AIR_TRIPLER = 0x21, AIR_METEORS = 0x22,
    MAX_AIRCRAFT = 30
};

class CAircraft                                        // 0xB4 bytes in the original
{
public:
    CAircraft();

    // Init(type, x, y, player): target (x, y), flies in from the side
    // away from it, counts a launch in the player's stats (+0x1C)
    void Init(int type, int x, int y, int player);
    // per tick of this frame: false -> remove
    bool Update();
    // the shadow on the ground (x + drawX, y + drawY)
    void DrawShadow(WORD* bits, int pitch);
    // the sprite in the air (y - altitude)
    void Draw(WORD* bits, int pitch);

    // where anti-air fire aims: the nose, at flying height
    int  AimX() const { return m_x + m_noseX; }
    int  AimY() const { return m_y - m_alt; }

    int   m_x, m_y;                                    // +0x04 / +0x08
    int   m_tx, m_ty;                                  // +0x0C / +0x10 target
    int   m_alt;                                       // +0x14 flying height (200, fighter 120)
    int   m_noseX;                                     // +0x18 aim offset (bomber +-50)
    int   m_id;                                        // +0x1C object id (kind 4)
    int   m_player;                                    // +0x20
    int   m_speed;                                     // +0x24 px per second (120)
    int   m_type;                                      // +0x28 0x1E..0x22
    int   m_hp;                                        // +0x2C
    bool  m_drawn;                                     // +0x30 draw-sort flag
    int   m_dir;                                       // +0x34 0 flies left, 1 flies right
    int   m_crashTimer;                                // +0x38 180: ticks from hp <= 0 to the end
    int   m_smokeTimer;                                // +0x3C next crash explosion
    int   m_frame, m_frames, m_animTimer, m_animDelay; // +0x40..+0x4C  body
    int   m_frameB, m_framesB, m_timerB, m_delayB;     // +0x50..+0x5C  carry-all rear
    int   m_frameC, m_framesC, m_timerC, m_delayC;     // +0x60..+0x6C  carry-all down
    int   m_dropTimer;                                 // +0x70
    int   m_dropState;                                 // +0x74 tripler shot sequence / meteors left
    int   m_dropOffX;                                  // +0x78 bomber: bombs land this far ahead
    int   m_drawX, m_drawY;                            // +0x7C / +0x80 sprite offset
    bool  m_hover;                                     // +0x84 tripler over the target
    int   m_payload;                                   // +0x88 carry-all cargo
    bool  m_sndIn, m_sndOut;                           // +0x8C / +0x8D carry-all sounds played
    int   m_engineTimer;                               // +0x94 bomber engine sound / fighter pass sound
    int   m_startX, m_startY;                          // +0x98 / +0x9C
    bool  m_fired;                                     // first weapon drop done

private:
    SowFrame TriplerFrame() const;
    int  TriplerStep() const;
    int  DrawX() const;
    bool StepBomber(int phase);
    bool StepCarryall(int phase);
    bool StepTripler();
    bool StepFighter();
    bool StepMeteors();
    bool CrashStep();
    void Drop(int arg);
    void LandUnits(int cx, int cy);
};

extern CAircraft* g_aircraft[3][MAX_AIRCRAFT];
extern int        g_aircraftCount[3];

// first free slot of the owner
// Returns the slot, -1 (and deletes the object) when the list is full.
int  AddAircraft(CAircraft* a);
// delete and trim the count
void RemoveAircraft(int player, int slot);
// new + Init + AddAircraft; payload >= 0 overrides the carry-all cargo (+0x88)
// and xShift moves the start point (both used by the land 1 / 4 openings..)
CAircraft* LaunchAircraft(int type, int x, int y, int player, int payload = -1, int xShift = 0);
// One meteor falling on (x, y) in map pixels (the meteor strike, code mods)
void DropMeteor(int x, int y, int player);
// Player air strike queue: one launch per AIR_QUEUE_DELAY ticks
enum { AIR_QUEUE_DELAY = 180 };
void QueueAirStrike(int type, int x, int y, int player);
// Target markers (local player) until each aircraft fires
void DrawAirStrikeMarkers();
void ClearAirStrikeQueue();
// one owner's list, Update, false -> RemoveAircraft
void UpdateAircraft(int player);
// shadows of every aircraft
void DrawAircraftShadows();
// the aircraft sorted by y, then the air effects
void DrawAircraft();
void FreeAircraft();
CAircraft* AircraftAt(int player, int slot);
// anti-air search over the aircraft of the other players: keeps the
// current target (cur*) while in range, else the nearest one; fighters (0x20) and
// wrecks are skipped. Ranges in cells, measured as cells * 50 px. true = found.
bool FindAircraftTarget(int x, int y, int rangeMin, int rangeMax, int player,
                        int curPlayer, int curSlot, int& outPlayer, int& outSlot);
// direct hit of a projectile on an aircraft (id kind 4): hp -= value
void DamageAircraft(int player, int slot, int value);
// hp (+0x2C) and speed (+0x24) right after Init, for the info box
bool AircraftStats(int type, int& hp, int& speed);

// The air effect list (crash explosions, fighter smoke), drawn above the aircraft
void UpdateAirEffects();
void AddAirEffect(class CEffect* e);
const std::vector<class CEffect*>& AirEffects();

// ---------------------------------------------------------------------------
//  Clouds
// ---------------------------------------------------------------------------
class CCloud                                           // 0x14 bytes in the original
{
public:
    CCloud();                                          // (calls Spawn)
    void Spawn();                                      // left of the map
    void Scatter();                                    // anywhere over the map
    bool Move();                                       // false once past the right edge
    void DrawShadow(WORD* bits, int pitch);
    void Draw(WORD* bits, int pitch);

    int m_x, m_y;                                      // +0x04 / +0x08
    int m_speed;                                       // +0x0C px per second, 10..39
    int m_frame;                                       // +0x10 clouds[0..4]
};

extern std::vector<CCloud*> g_clouds;
// (clouds part): level 0..4 of SowSettings::clouds -> 0 / 13 / 32 / 45 / 70
void SetCloudLevel(int level);
void UpdateClouds();
void DrawCloudShadows();
void DrawClouds();
void FreeClouds();
